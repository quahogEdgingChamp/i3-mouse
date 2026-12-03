// The text of every Help topic. Keys that can change (the shortcut for mouse
// mode, the hint letters) are read from the running config.
import AppKit
import SwiftUI

enum HelpPages {
    @ViewBuilder
    static func content(for topic: HelpTopic, model: AppModel) -> some View {
        switch topic {
        case .start: StartPage(model: model)
        case .mouse: MousePage(model: model)
        case .hints: HintsPage(model: model)
        case .grid: GridPage(model: model)
        case .scrolling: ScrollingPage(model: model)
        case .keys: AllKeysPage(model: model)
        case .homeRow: HomeRowPage(model: model)
        case .customizing: CustomizingPage(model: model)
        case .troubleshooting: TroubleshootingPage(model: model)
        }
    }
}

private func number(_ v: Double) -> String { String(format: "%g", v) }

// MARK: - Getting started

private struct StartPage: View {
    @Bindable var model: AppModel
    var body: some View {
        let toggle = model.activation("normal") ?? "⌘M"
        P("i3-mouse moves the pointer, clicks, scrolls and drags from the keyboard. It works like i3 and vim: it has **modes**. While a mode is on, your keys control the pointer. While no mode is on, every key goes to your apps as usual.")

        HelpSection(title: "Try it in four steps") {
            Card(spacing: 16) {
                Step(number: 1, title: "Turn on mouse mode", keys: [toggle],
                     text: "A teal ring appears around the pointer. That ring means a mode is on.")
                Step(number: 2, title: "Move the pointer", keys: ["H", "J", "K", "L"],
                     text: "Left, down, up, right, as in vim. Tap for a small step, hold to speed up.")
                Step(number: 3, title: "Click", keys: ["Space"],
                     text: "Left click. Press it twice quickly for a double click.")
                Step(number: 4, title: "Go back to typing", keys: ["esc"],
                     text: "The ring goes away and your keys work normally again.")
            }
        }

        Callout("Press **?** in any mode to see the keys of that mode. Press it again to hide them.",
                symbol: "questionmark.circle")

        HelpSection(title: "Other ways to point") {
            KeyRow(["F"], "**Hints.** Labels cover the screen. Type one and the pointer jumps there.", keyWidth: 40)
            KeyRow(["G"], "**Grid.** Halve the screen again and again until you reach the spot.", keyWidth: 40)
            KeyRow(["S"], "**Scroll mode.** H J K L scroll instead of move.", keyWidth: 40)
            P("These keys work in mouse mode. The topics in the sidebar explain each one.", secondary: true)
        }

        HelpSection(title: "The menu bar icon") {
            P("i3-mouse lives in the menu bar. Click its icon for the current mode, Settings and Help. The icon shows what is going on.")
            Card(spacing: 10) {
                StatusIconRow(glyph: .idle, name: "Ring", text: "Ready. No mode is on.")
                StatusIconRow(glyph: .active, name: "Filled ring", text: "A mode is on.")
                StatusIconRow(glyph: .paused, name: "Dashed ring", text: "Paused. i3-mouse ignores your keys.")
                StatusIconRow(glyph: .locked, name: "Padlock", text: "Secure Input is on, so macOS hides your keys from i3-mouse.")
                StatusIconRow(glyph: .needsPermission, name: "Exclamation mark", text: "i3-mouse needs a permission before it can work.")
            }
        }

        Callout("The keys on these pages are the defaults. You can change them in Settings or in the config file. This page shows the keys you have now where it can.",
                symbol: "slider.horizontal.3")
    }
}

// MARK: - Mouse mode

private struct MousePage: View {
    @Bindable var model: AppModel
    var body: some View {
        let toggle = model.activation("normal") ?? "⌘M"
        let fast = Keys.modifierName(model.values.fastModifier)
        let slow = Keys.modifierName(model.values.slowModifier)
        P("Mouse mode is the main mode. Turn it on with **\(toggle)**. Keys you do not use here are swallowed, so nothing you press leaks into the app below, except ⌘ chords: ⌘C, ⌘V and ⌘Tab still reach the app.")

        HelpSection(title: "Moving") {
            KeyRow(["H", "J", "K", "L"], "Left, down, up, right. The arrow keys work too.")
            P("A tap moves a small step. Hold a key and the pointer speeds up. Add a modifier to change the pace.")
            KeyRow(["F", Keys.modGlyphs(model.values.fastModifier).isEmpty ? "–" : Keys.modGlyphs(model.values.fastModifier)], "Hold for **faster**, ×\(number(model.values.fastMultiplier)). \(fast) is the setting. On a home-row-mods keyboard, F is Shift.")
            KeyRow(["D", Keys.modGlyphs(model.values.slowModifier).isEmpty ? "–" : Keys.modGlyphs(model.values.slowModifier)], "Hold for **slower**, ×\(number(model.values.slowMultiplier)), for pixel-precise moves. \(slow) is the setting. D is Option on those keyboards.")
        }

        HelpSection(title: "Clicking") {
            KeyRow(["Space", "M"], "Left click.")
            KeyRow(["."], "Right click.")
            KeyRow([","], "Middle click.")
            KeyRow(["↩"], "Left click, then back to typing.")
            P("Press a click key again quickly for a double click, and a third time for a triple click. That selects a word, then a line.")
        }

        HelpSection(title: "Dragging") {
            KeyRow(["V"], "Hold the left button down. Move the pointer, then press **V** or **Space** to let go.")
            Callout("While you drag, Command shortcuts still reach the app. Drag over some text, then press **⌘C** to copy it.",
                    symbol: "doc.on.clipboard")
        }

        HelpSection(title: "Scrolling, screens and the centre") {
            KeyRow(["Y", "N"], "Scroll up and down. See Scrolling for more.")
            KeyRow(["Z"], "Put the pointer in the centre of the screen.")
            KeyRow(["O", "⇧O"], "Jump to the next or the previous display.")
        }

        HelpSection(title: "Leaving") {
            KeyRow(["esc", "I", "Q", toggle], "Back to typing.", keyWidth: 150)
            P("**esc** always leaves a mode, even if you break the config file.", secondary: true)
        }
    }
}

// MARK: - Hints

private struct HintsPage: View {
    @Bindable var model: AppModel
    var body: some View {
        let hint = model.activation("hint") ?? "⇧⌘M"
        let then = Bindings.title(ofMode: model.values.hintThen)
        P("Hints work like Vimium for the whole screen. Labels of two letters cover the screen. Type a label and the pointer jumps there.")

        HelpSection(title: "How to use hints") {
            Card(spacing: 14) {
                Step(number: 1, title: "Show the labels", keys: ["F"],
                     text: "Press **F** in mouse mode. To go straight to hints from typing, press **\(hint)**.")
                Step(number: 2, title: "Type a label",
                     text: "Type its two letters. Typed letters are drawn in amber. The pointer jumps when the label is complete.")
                Step(number: 3, title: "Carry on",
                     text: model.values.hintThen == "default"
                        ? "The pointer is there and your keys type again\(model.values.hintClick ? ", after a click at the spot" : "")."
                        : "You land in **\(then.lowercased())**\(model.values.hintClick ? ", after a click at the spot" : ""). Press **Space** to click, or **↩** to click and leave.")
            }
        }

        HelpSection(title: "While labels are showing") {
            KeyRow(["⌫"], "Delete the last letter you typed.")
            KeyRow(["esc"], "Cancel and go back to typing.")
        }

        Callout("Labels are physical keys. They work in any keyboard layout, for example Russian: type the key at that place on the keyboard.",
                symbol: "globe")

        HelpSection(title: "Settings for hints") {
            P("The first two are in Settings › General, the rest in Settings › Hints.")
            RefRow(name: "After choosing a hint", text: "Which mode you land in. The default is mouse mode.", nameWidth: 190, mono: false)
            RefRow(name: "Click where the hint lands", text: "Also click at the spot. Off by default.", nameWidth: 190, mono: false)
            RefRow(name: "Letters, size, spacing", text: "Which keys make the labels, and how big and far apart they are. On a big display the labels spread out so they stay two letters long.", nameWidth: 190, mono: false)
        }
    }
}

// MARK: - Grid

private struct GridPage: View {
    @Bindable var model: AppModel
    var body: some View {
        P("Grid mode finds any spot by halving the screen. Each press keeps one half, and the pointer sits in the middle of what is left.")

        HelpSection(title: "How to use the grid") {
            Card(spacing: 14) {
                Step(number: 1, title: "Start", keys: ["G"], text: "Press **G** in mouse mode. The grid covers the display.")
                Step(number: 2, title: "Keep a half", keys: ["H", "J", "K", "L"],
                     text: "**H** keeps the left half, **L** the right, **K** the top and **J** the bottom.")
                Step(number: 3, title: "Click", keys: ["Space", "↩"],
                     text: "About ten presses bring a whole display down to the size of a button. **↩** clicks and goes back to typing; **G** goes back to mouse mode for a last nudge.")
            }
        }

        HelpSection(title: "More keys in grid mode") {
            KeyRow(["⌫"], "Undo the last step.")
            KeyRow(["O"], "Move the grid to the next display.")
            KeyRow([".", ","], "Right click, middle click.")
            KeyRow(["G", "⇥"], "Go back to mouse mode.")
            KeyRow(["esc"], "Back to typing.")
        }

        Callout("Use the grid when a hint label covers the thing you want to hit, or when there is nothing to label, like a spot in an image.",
                symbol: "lightbulb")
    }
}

// MARK: - Scrolling

private struct ScrollingPage: View {
    @Bindable var model: AppModel
    var body: some View {
        P("There are two ways to scroll. Use the quick one for a short scroll and scroll mode for a long page.")

        HelpSection(title: "Quick scrolling in mouse mode") {
            KeyRow(["Y"], "Scroll up while held.")
            KeyRow(["N"], "Scroll down while held.")
            P("**Y** sits above **H** and **N** below it, so they are easy to reach.", secondary: true)
        }

        HelpSection(title: "Scroll mode") {
            KeyRow(["S"], "Turn scroll mode on. Press it again to go back to mouse mode.")
            KeyRow(["H", "J", "K", "L"], "Scroll left, down, up, right. Hold a key to speed up.")
            KeyRow(["Space"], "Click without leaving scroll mode.")
            KeyRow(["↩"], "Click and go back to typing.")
        }

        HelpSection(title: "Wrong direction?") {
            P("Turn on **Reverse** in Settings › Scrolling. In the config file, the line is `scroll_invert yes`. Speed, top speed and step size are in the same place.")
        }
    }
}

// MARK: - All keys

private struct AllKeysPage: View {
    @Bindable var model: AppModel
    var body: some View {
        let _ = model.revision        // refresh after the config reloads
        P("Every mode and every key in it, read from your config as it is now. Press **?** in a mode to see the same list on screen.")

        ForEach(Bindings.modes(), id: \.self) { mode in
            ModeKeys(model: model, mode: mode)
        }
    }
}

private struct ModeKeys: View {
    @Bindable var model: AppModel
    let mode: String

    var body: some View {
        let rows = Bindings.rows(forMode: Bindings.modeIndex(mode))
        let groups = Dictionary(grouping: rows, by: \.group)
        let order = ["Hints", "Move", "Click", "Scroll", "Grid", "Modes", "Other"].filter { groups[$0] != nil }
        HelpSection(title: mode == "default" ? "Global (while typing)" : Bindings.title(ofMode: mode)) {
            if mode == "default" {
                P("These work in every app, when no mode is on.", secondary: true)
            }
            Card(spacing: 14) {
                if mode == "hint" {
                    VStack(alignment: .leading, spacing: 6) {
                        groupLabel("Hints")
                        KeyRow(Array(model.values.hintChars.uppercased().prefix(3).map(String.init)) + ["…"],
                               "Type a label", keyWidth: 150)
                        ForEach(groups["Hints"] ?? []) { KeyRow($0.keys, $0.action, keyWidth: 150) }
                    }
                }
                ForEach(order.filter { !($0 == "Hints" && mode == "hint") }, id: \.self) { g in
                    VStack(alignment: .leading, spacing: 6) {
                        groupLabel(g)
                        ForEach(groups[g] ?? []) { KeyRow($0.keys, $0.action, keyWidth: 150) }
                    }
                }
                if rows.isEmpty && mode != "hint" {
                    Text("No keys are bound in this mode.").font(.callout).foregroundStyle(.secondary)
                }
            }
        }
    }

    private func groupLabel(_ g: String) -> some View {
        Text(g.uppercased())
            .font(.system(size: 10.5, weight: .semibold))
            .tracking(0.4)
            .foregroundStyle(Brand.tealColor)
            .accessibilityAddTraits(.isHeader)
    }
}

// MARK: - Home-row mods

private struct HomeRowPage: View {
    @Bindable var model: AppModel
    var body: some View {
        P("On a split keyboard like the Corne, the letters under your fingers often double as modifiers. **J**, **K** and **L** are Shift, Option and Control when you hold them, and letters when you tap them. That causes one problem for i3-mouse, and a setting fixes it.")

        HelpSection(title: "The problem") {
            P("To move the pointer down you hold **J**. Held, **J** sends Shift, not the letter **j**. Without help, the pointer would not move.")
        }

        HelpSection(title: "The fix") {
            P("While a mode is on, a held right-side modifier counts as the letter under it. These lines in the config file do that, and they are on by default:")
            CodeBlock(text: "modtap RShift j\nmodtap RAlt   k\nmodtap RCtrl  l")
            P("So holding **J** still moves down, holding **K** moves up, and holding **L** moves right.")
        }

        HelpSection(title: "Check that it works on your board") {
            Card(spacing: 14) {
                Step(number: 1, title: "Open the key viewer",
                     text: "Go to Settings › Advanced › Key viewer.")
                Step(number: 2, title: "Hold J",
                     text: "If it shows **Right ⇧**, the board sends the right-hand modifier and it works.")
                Step(number: 3, title: "See Left ⇧ instead?",
                     text: "Change the keymap so the right hand sends right-hand modifiers (`RSFT_T(KC_J)`, not `LSFT_T(KC_J)`). Or hold your NAV layer and use the arrow keys, which always work.")
            }
            HelpButtons {
                Button("Open Settings") { Windows.shared.show(.settings, pane: .advanced) }
            }
        }

        Callout("Taps never have this problem. A tapped **J** is always a **j**.", symbol: "hand.tap")
    }
}

// MARK: - Customizing

private struct CustomizingPage: View {
    @Bindable var model: AppModel
    var body: some View {
        P("Most things are in the Settings window. For everything else, edit the config file. The Settings window writes to the same file, so the two always agree.")

        HelpSection(title: "The config file") {
            P("It is at **\(model.store.path)**. It uses i3 syntax and is read again whenever you save it. If the file has a mistake, the menu bar item reports it and the settings that last loaded stay in use (the built-in ones if it failed at startup) until you fix it.")
            HelpButtons {
                Button("Open Config File") { MenuActions.shared.openConfig() }
                    .buttonStyle(.borderedProminent)
                Button("Reveal in Finder") { MenuActions.shared.revealConfig() }
                Button("Reload") { MenuActions.shared.reload() }
            }
            P("Opening the file for the first time makes a copy of the built-in settings. The file replaces the built-in settings completely, as in i3. Settings keeps your comments when it changes a line.", secondary: true)
        }

        HelpSection(title: "A small example") {
            CodeBlock(text: """
            set $toggle Super+m         # a variable
            speed 400                   # a setting
            bindsym $toggle mode normal # a key in the default mode

            mode "normal" {
                bindsym h move left
                bindsym Return click left, mode default
            }
            """)
            P("Chain commands with a comma, as in `click left, mode default`. Modes named **hint** and **grid** get the hint labels and the grid. Any other name is a plain mode with the cursor ring.")
            P("Keys are physical keys, named by where they sit on a US keyboard. A binding on `h` stays on that key in any layout.", secondary: true)
        }

        HelpSection(title: "Settings") {
            Card(spacing: 9) {
                RefRow(name: "speed", text: "Speed when a move key goes down, in points per second. Default 300.")
                RefRow(name: "max_speed", text: "Top speed. Default 1800.")
                RefRow(name: "acceleration", text: "How fast it gets there, in points per second squared. Default 2400.")
                RefRow(name: "step", text: "A tap moves at least this far. Default 12.")
                RefRow(name: "fast_modifier", text: "Modifier held with a move key to go faster. Default Shift.")
                RefRow(name: "slow_modifier", text: "Modifier held to go slower. Default Alt.")
                RefRow(name: "fast_multiplier", text: "How much faster. Default 3.")
                RefRow(name: "slow_multiplier", text: "How much slower. Default 0.2.")
                RefRow(name: "scroll_speed", text: "Speed when a scroll key goes down. Default 800.")
                RefRow(name: "scroll_max_speed", text: "Top scroll speed. Default 4000.")
                RefRow(name: "scroll_acceleration", text: "How fast scrolling speeds up. Default 3000.")
                RefRow(name: "scroll_step", text: "A tap scrolls at least this far. Default 40.")
                RefRow(name: "scroll_invert", text: "`yes` reverses the scroll direction. Default no.")
                RefRow(name: "modtap", text: "`modtap RShift j`: a held modifier acts as that letter while a mode is on. See Home-row mods.")
                RefRow(name: "passthrough", text: "Chords with this modifier that are not bound still reach the app while a mode is on. Default Super (Command).")
                RefRow(name: "hint_chars", text: "The keys that make hint labels. Default is all letters, home row first.")
                RefRow(name: "hint_spacing", text: "Distance between hints. It grows so labels stay two letters. Default 70.")
                RefRow(name: "hint_font_size", text: "Size of the label text. Default 13.")
                RefRow(name: "hint_then", text: "The mode after you pick a hint. Default normal.")
                RefRow(name: "hint_click", text: "`yes` also clicks where the hint lands. Default no.")
                RefRow(name: "idle_timeout", text: "Leave a mode after this many seconds without a key. 0 means never.")
                RefRow(name: "exclude_app", text: "A bundle id of an app that keeps all its keys while in front. Add one line per app.")
                RefRow(name: "indicator_size", text: "Size of the ring around the pointer. Default 22.")
                RefRow(name: "color <element>", text: "A colour as `#rrggbb` or `#rrggbbaa`. Elements: indicator, indicator_drag, hint_bg, hint_fg, hint_typed, grid.")
            }
        }

        HelpSection(title: "Commands") {
            P("A binding is `bindsym <key> <command>`.", secondary: true)
            Card(spacing: 9) {
                RefRow(name: "mode <name>", text: "Switch to a mode. `mode default` goes back to typing.", nameWidth: 190)
                RefRow(name: "exit", text: "Leave every mode.", nameWidth: 190)
                RefRow(name: "move <direction>", text: "Move the pointer while the key is held. Directions: left, right, up, down.", nameWidth: 190)
                RefRow(name: "scroll <direction>", text: "Scroll while the key is held.", nameWidth: 190)
                RefRow(name: "speed slow|fast", text: "Change speed while the key is held.", nameWidth: 190)
                RefRow(name: "click [button]", text: "Click left, right or middle. Quick repeats become double and triple clicks.", nameWidth: 190)
                RefRow(name: "drag [button]", text: "Press the button and keep it down. Use it again to let go.", nameWidth: 190)
                RefRow(name: "center", text: "Move the pointer to the middle of the screen.", nameWidth: 190)
                RefRow(name: "screen next|prev", text: "Move the pointer to the next or the previous display.", nameWidth: 190)
                RefRow(name: "grid <half>", text: "In grid mode, keep left, right, up or down. Also `undo` and `reset`.", nameWidth: 190)
                RefRow(name: "hint undo", text: "In hint mode, delete the last typed letter.", nameWidth: 190)
                RefRow(name: "reload", text: "Read the config file again.", nameWidth: 190)
                RefRow(name: "help", text: "Show or hide the keys of the current mode.", nameWidth: 190)
                RefRow(name: "nop", text: "Swallow the key and do nothing.", nameWidth: 190)
            }
        }
    }
}

// MARK: - Troubleshooting

private struct TroubleshootingPage: View {
    @Bindable var model: AppModel
    var body: some View {
        let toggle = model.activation("normal") ?? "⌘M"
        HelpSection(title: "The shortcut does nothing") {
            P("i3-mouse needs a permission. Open System Settings › Privacy & Security › **Accessibility** and turn on i3-mouse. On macOS 27 the list is called **Device Control and Data Access**. A menu bar icon with an exclamation mark means it is missing.")
            P("If it is on but **\(toggle)** still does nothing, macOS may be holding an entry from an older copy of the app. Select i3-mouse in the list, remove it with **–**, and add it again. Or use Settings › Advanced › Reset Permission.")
            HelpButtons {
                Button("Open Settings") { Windows.shared.show(.settings, pane: .advanced) }
            }
        }

        HelpSection(title: "A padlock in the menu bar") {
            P("Password fields turn on **Secure Input**. macOS then hides every key from apps like this one, until you leave the field. The menu bar shows a padlock and names the app that holds it. Click somewhere else and it clears.")
        }

        HelpSection(title: "“macOS can't verify the app”") {
            P("This shows up after you download the app. Open System Settings › Privacy & Security, scroll down and choose **Open Anyway**. Or run this in Terminal:")
            CodeBlock(text: "xattr -dr com.apple.quarantine /Applications/i3-mouse.app")
        }

        HelpSection(title: "A game or remote desktop needs every key") {
            P("Add the app in Settings › Apps. i3-mouse then stays out of the way while that app is in front. A menu bar line says “off in this app”.")
            HelpButtons {
                Button("Open Apps Settings") { Windows.shared.show(.settings, pane: .apps) }
            }
        }

        HelpSection(title: "Scrolling goes the wrong way") {
            P("Turn on **Reverse** in Settings › Scrolling.")
            HelpButtons {
                Button("Open Scrolling Settings") { Windows.shared.show(.settings, pane: .scrolling) }
            }
        }

        HelpSection(title: "Collecting information") {
            P("If you ask for help, include a report. Copy it from Settings › Advanced › Copy Diagnostics, or with the button below. The log is at `~/Library/Logs/i3-mouse.log`. In Terminal, `i3-mouse --doctor` checks the setup and prints what it finds.")
            HelpButtons {
                Button("Copy Diagnostics") { MenuActions.shared.copyDiagnostics() }
                Button("Open Log") { MenuActions.shared.openLog() }
            }
        }
    }
}
