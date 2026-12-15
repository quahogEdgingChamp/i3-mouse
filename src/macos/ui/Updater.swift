// Updates: asks GitHub for the newest release now and then, and on request
// downloads its disk image, checks it is signed like this copy, swaps it for
// the app in place and starts it. The swap is a single rename, so any failure
// leaves the installed app as it was.
import AppKit
import Observation
import Security

@Observable
final class Updater {
    static let shared = Updater()
    /// i3-mouse --update posts this; the running copy listens (see ui_update_remote).
    static let note = "local.i3mouse.update"

    enum State: Equatable {
        case idle, checking, upToDate
        case available(String), downloading(String), installing(String)
        case checkFailed(String), failed(String)
    }

    struct Release {
        let version: String
        let dmg: URL
    }

    private(set) var state = State.idle
    private(set) var release: Release?      // a newer version than this one, once known
    private var installAfterCheck = false

    var automatic: Bool = UserDefaults.standard.object(forKey: "checkForUpdates") as? Bool ?? true {
        didSet { UserDefaults.standard.set(automatic, forKey: "checkForUpdates") }
    }

    var working: Bool {
        switch state {
        case .downloading, .installing: return true
        default: return false
        }
    }

    /// The line under the version in Settings › About.
    var statusText: String {
        switch state {
        case .idle:
            guard let lastCheck else { return "Not checked yet." }
            return "Last checked \(lastCheck.formatted(date: .abbreviated, time: .shortened))."
        case .checking: return "Checking for updates…"
        case .upToDate: return "i3-mouse is up to date."
        case .available(let v): return "Version \(v) is available."
        case .downloading(let v): return "Downloading \(v)…"
        case .installing(let v): return "Installing \(v)…"
        case .checkFailed(let why): return "Couldn't check for updates: \(why)."
        case .failed(let why): return "Update failed: \(why)."
        }
    }

    private let version = String(cString: app_version())

    // MARK: checking

    func start() {
        DistributedNotificationCenter.default().addObserver(forName: .init(Updater.note), object: nil, queue: .main) { _ in
            Updater.shared.check(thenInstall: true)
        }
        // a minute after every launch, so a restart doesn't hide an update found
        // before; then daily by the clock (an hourly timer keeps going over sleep)
        DispatchQueue.main.asyncAfter(deadline: .now() + 60) {
            if self.automatic { self.check() }
            Timer.scheduledTimer(withTimeInterval: 3600, repeats: true) { _ in
                if self.automatic, Date().timeIntervalSince(self.lastCheck ?? .distantPast) >= 24 * 3600 { self.check() }
            }
        }
    }

    /// Kept between runs only to show it.
    private var lastCheck: Date? { UserDefaults.standard.object(forKey: "lastUpdateCheck") as? Date }

    func check(thenInstall: Bool = false) {
        if working { return }
        installAfterCheck = installAfterCheck || thenInstall
        if state == .checking { return }
        state = .checking
        UserDefaults.standard.set(Date(), forKey: "lastUpdateCheck")

        var url = I3M_UPDATE_URL
        if let env = ProcessInfo.processInfo.environment["I3M_UPDATE_URL"], !env.isEmpty { url = env }
        guard let api = URL(string: url) else { return finishCheck(.failure("the address \(url) is not valid")) }
        var req = request(api, timeout: 20)
        req.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        req.setValue("2022-11-28", forHTTPHeaderField: "X-GitHub-Api-Version")
        session.dataTask(with: req) { data, response, error in
            let result = Updater.read(data, response, error)
            DispatchQueue.main.async { self.finishCheck(result) }
        }.resume()
    }

    private enum CheckResult { case newer(Release), current, failure(String) }

    private func finishCheck(_ result: CheckResult) {
        let install = installAfterCheck
        installAfterCheck = false
        switch result {
        case .newer(let r):
            release = r
            state = .available(r.version)
            log("update check: \(r.version) is available")
            if install { self.install() }
        case .current:
            release = nil
            state = .upToDate
            log("update check: up to date")
        case .failure(let why):
            log("update check failed: \(why)")
            // a version found before is still on offer
            if let release { state = .available(release.version) } else { state = .checkFailed(why) }
        }
    }

    private static func read(_ data: Data?, _ response: URLResponse?, _ error: Error?) -> CheckResult {
        if let error { return .failure(reason(error)) }
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        // GitHub allows 60 unsigned requests an hour from one address
        if status == 403 || status == 429 { return .failure("GitHub asks to wait, try again later") }
        guard status == 200, let data else { return .failure("the server answered \(status)") }
        struct Asset: Decodable { let name: String; let browser_download_url: String }
        struct Doc: Decodable {
            let tag_name: String
            let draft: Bool?, prerelease: Bool?
            let assets: [Asset]?
        }
        guard let doc = try? JSONDecoder().decode(Doc.self, from: data) else {
            return .failure("the answer was not a release")
        }
        let v = doc.tag_name.hasPrefix("v") ? String(doc.tag_name.dropFirst()) : doc.tag_name
        guard doc.draft != true, doc.prerelease != true,
              update_compare(v, app_version()) > 0 else { return .current }
        // a release without a Mac disk image is no update for this Mac
        guard let asset = doc.assets?.first(where: { $0.name == "i3-mouse-\(v).dmg" }),
              let dmg = URL(string: asset.browser_download_url) else { return .current }
        return .newer(Release(version: v, dmg: dmg))
    }

    // MARK: installing

    func install() {
        guard let release, !working else { return }
        if state == .checking { installAfterCheck = true; return }
        let v = release.version
        let target = Bundle.main.bundleURL
        guard Bundle.main.bundleIdentifier == "local.i3mouse" else {
            return fail("i3-mouse is not running from its app")
        }
        state = .downloading(v)
        log("updating to \(v): downloading \(release.dmg.absoluteString)")
        session.downloadTask(with: request(release.dmg, timeout: 120)) { file, response, error in
            // the file is gone once this returns: move it somewhere of our own
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            var outcome: Result<URL, Failure>
            if let error { outcome = .failure(Failure(Updater.reason(error))) }
            else if status != 200 { outcome = .failure(Failure("the download failed (HTTP \(status))")) }
            else if let file {
                do throws(Failure) { outcome = .success(try Updater.keep(file, as: "i3-mouse-\(v).dmg")) }
                catch { outcome = .failure(error) }
            }
            else { outcome = .failure(Failure("the download failed")) }
            DispatchQueue.main.async {
                switch outcome {
                case .failure(let f): self.fail(f.why)
                case .success(let dmg):
                    self.state = .installing(v)
                    DispatchQueue.global(qos: .userInitiated).async {
                        var failure: Failure?
                        do throws(Failure) { try Updater.swap(dmg, version: v, into: target) } catch { failure = error }
                        DispatchQueue.main.async { self.installed(failure, dmg: dmg, version: v, target: target) }
                    }
                }
            }
        }.resume()
    }

    private func installed(_ failure: Failure?, dmg: URL, version v: String, target: URL) {
        if let f = failure {
            if f.handOver {
                // macOS refused the swap; let the person drag the new copy over by hand
                let kept = FileManager.default.homeDirectoryForCurrentUser
                    .appendingPathComponent("Downloads/i3-mouse-\(v).dmg")
                try? FileManager.default.removeItem(at: kept)
                if (try? FileManager.default.moveItem(at: dmg, to: kept)) != nil { NSWorkspace.shared.open(kept) }
            }
            try? FileManager.default.removeItem(at: dmg.deletingLastPathComponent())
            return fail(f.why)
        }
        try? FileManager.default.removeItem(at: dmg.deletingLastPathComponent())
        log("updated to \(v); starting it")
        relaunch(target)
    }

    private func fail(_ why: String) {
        state = .failed(why)
        log("update failed: \(why)")
        Windows.shared.show(.settings, pane: .about)
    }

    /// Starts the new copy once this one has gone, then quits the usual way.
    private func relaunch(_ app: URL) {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/sh")
        p.arguments = ["-c", "while kill -0 \(getpid()) 2>/dev/null; do sleep 0.1; done; exec /usr/bin/open \"$0\"", app.path]
        p.standardInput = FileHandle.nullDevice
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return fail("couldn't start the new version: \(error.localizedDescription)") }
        NSApp.terminate(nil)
    }

    struct Failure: Error {
        let why: String
        var handOver = false            // the new copy is fine, only the swap was refused
        init(_ why: String, handOver: Bool = false) { self.why = why; self.handOver = handOver }
    }

    /// Moves a finished download into a private folder of its own.
    private static func keep(_ file: URL, as name: String) throws(Failure) -> URL {
        let dir = URL(fileURLWithPath: NSTemporaryDirectory()).appendingPathComponent("i3-mouse-update-" + UUID().uuidString)
        let dest = dir.appendingPathComponent(name)
        do {
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            try FileManager.default.moveItem(at: file, to: dest)
        } catch {
            throw Failure("couldn't keep the download: \(error.localizedDescription)")
        }
        return dest
    }

    /// Copies the app out of the disk image next to the installed one, checks
    /// it, and swaps the two. Runs off the main thread. Every way out but a
    /// successful swap leaves the installed app untouched and nothing behind.
    private static func swap(_ dmg: URL, version v: String, into target: URL) throws(Failure) {
        let fm = FileManager.default
        let mount = dmg.deletingLastPathComponent().appendingPathComponent("mount")
        do { try fm.createDirectory(at: mount, withIntermediateDirectories: false) }
        catch { throw Failure("couldn't open the disk image") }
        let attach = ["attach", dmg.path, "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mount.path]
        var (ok, out) = run("/usr/bin/hdiutil", attach)
        if !ok && out.localizedCaseInsensitiveContains("busy") {
            _ = run("/usr/bin/hdiutil", ["detach", mount.path, "-force"])
            (ok, out) = run("/usr/bin/hdiutil", attach)
        }
        guard ok else { throw Failure("couldn't open the disk image (\(firstLine(out)))") }

        // staged beside the installed app: a rename can only swap on one volume
        let parent = target.deletingLastPathComponent()
        var template = Array(parent.appendingPathComponent(".i3-mouse-update-XXXXXX").path.utf8CString)
        guard let made = mkdtemp(&template) else {
            _ = run("/usr/bin/hdiutil", ["detach", mount.path, "-force"])
            throw Failure("couldn't write to \(parent.path) (\(String(cString: strerror(errno))))")
        }
        let staging = URL(fileURLWithPath: String(cString: made))
        let staged = staging.appendingPathComponent(target.lastPathComponent)
        var swapped = false
        defer { if !swapped { try? fm.removeItem(at: staging) } }

        let copied = run("/usr/bin/ditto", [mount.appendingPathComponent("i3-mouse.app").path, staged.path])
        _ = run("/usr/bin/hdiutil", ["detach", mount.path, "-force"])
        guard copied.ok else { throw Failure("couldn't copy the new version (\(firstLine(copied.out)))") }

        unquarantine(staged)
        // nothing writes into the staged copy from here on
        try verify(staged, version: v)

        if renamex_np(staged.path, target.path, UInt32(RENAME_SWAP)) != 0 {
            let why = String(cString: strerror(errno))
            throw Failure("macOS didn't let i3-mouse replace \(target.path) (\(why)); drag the new version into Applications from the disk image in Downloads",
                          handOver: true)
        }
        swapped = true
        // the old copy is in the staging folder now
        if (try? fm.removeItem(at: staging)) == nil {
            log("update: couldn't remove \(staging.path); moving it to the Trash")
            try? fm.trashItem(at: staging, resultingItemURL: nil)
        }
    }

    /// The new copy must satisfy this copy's own designated requirement (the
    /// same identifier and signing certificate) and be the version announced.
    private static func verify(_ app: URL, version v: String) throws(Failure) {
        let info = NSDictionary(contentsOf: app.appendingPathComponent("Contents/Info.plist"))
        guard info?["CFBundleIdentifier"] as? String == "local.i3mouse" else {
            throw Failure("the disk image holds no i3-mouse app")
        }
        let found = info?["CFBundleShortVersionString"] as? String ?? "?"
        guard found == v else { throw Failure("the disk image holds version \(found), not \(v)") }

        var me: SecCode?
        var mine: SecStaticCode?
        var requirement: SecRequirement?
        guard SecCodeCopySelf([], &me) == errSecSuccess, let me,
              SecCodeCopyStaticCode(me, [], &mine) == errSecSuccess, let mine,
              SecCodeCopyDesignatedRequirement(mine, [], &requirement) == errSecSuccess, let requirement else {
            throw Failure("this copy of i3-mouse has no signature to compare with")
        }
        var code: SecStaticCode?
        guard SecStaticCodeCreateWithPath(app as CFURL, [], &code) == errSecSuccess, let code else {
            throw Failure("the new version has no signature")
        }
        let flags = SecCSFlags(rawValue: kSecCSCheckAllArchitectures | kSecCSStrictValidate | kSecCSCheckNestedCode)
        var error: Unmanaged<CFError>?
        let status = SecStaticCodeCheckValidityWithErrors(code, flags, requirement, &error)
        guard status == errSecSuccess else {
            let detail = error?.takeRetainedValue().localizedDescription ?? "error \(status)"
            log("update: signature check: \(detail)")
            throw Failure("the new version isn't signed like this one")
        }
    }

    /// A copy from a disk image carries no quarantine, but one that does must
    /// not be stopped by Gatekeeper on its first launch.
    private static func unquarantine(_ root: URL) {
        removexattr(root.path, "com.apple.quarantine", XATTR_NOFOLLOW)
        let all = FileManager.default.enumerator(at: root, includingPropertiesForKeys: nil)
        while let url = all?.nextObject() as? URL {
            removexattr(url.path, "com.apple.quarantine", XATTR_NOFOLLOW)
        }
    }

    // MARK: helpers

    private let session = URLSession(configuration: .ephemeral)   // no cache: always the newest answer

    private func request(_ url: URL, timeout: TimeInterval) -> URLRequest {
        var r = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: timeout)
        r.setValue("i3-mouse/\(version)", forHTTPHeaderField: "User-Agent")
        return r
    }

    /// A system error as the end of a sentence: "could not connect to the server".
    private static func reason(_ error: Error) -> String {
        var s = error.localizedDescription
        while s.hasSuffix(".") { s.removeLast() }
        if let first = s.first, s.dropFirst().first?.isLowercase == true { s = first.lowercased() + s.dropFirst() }
        return s
    }

    private static func firstLine(_ s: String) -> String {
        let line = s.split(separator: "\n").first.map(String.init) ?? ""
        return line.trimmingCharacters(in: .whitespaces).trimmingCharacters(in: CharacterSet(charactersIn: "."))
    }

    private static func run(_ tool: String, _ args: [String]) -> (ok: Bool, out: String) {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: tool)
        p.arguments = args
        let pipe = Pipe()
        p.standardOutput = pipe
        p.standardError = pipe
        p.standardInput = FileHandle.nullDevice
        do { try p.run() } catch { return (false, error.localizedDescription) }
        let out = String(decoding: pipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        p.waitUntilExit()
        return (p.terminationStatus == 0, out)
    }
}

/// The app's stderr is its log file (~/Library/Logs/i3-mouse.log).
private func log(_ line: String) {
    fputs("i3-mouse: \(line)\n", stderr)
}

/// i3-mouse --update: asks the copy that runs to check now and install a newer
/// version. Non-zero when no copy runs.
@_cdecl("ui_update_remote")
public func ui_update_remote() -> Int32 {
    // the running copy holds this lock for as long as it runs (macos.m)
    let fd = open(NSHomeDirectory() + "/Library/Caches/local.i3mouse.lock", O_RDONLY | O_CLOEXEC)
    guard fd >= 0 else { return 1 }
    defer { close(fd) }
    if flock(fd, LOCK_EX | LOCK_NB) == 0 { return 1 }
    DistributedNotificationCenter.default().postNotificationName(.init(Updater.note), object: nil, userInfo: nil,
                                                                 deliverImmediately: true)
    return 0
}
