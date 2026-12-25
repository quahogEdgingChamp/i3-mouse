/* What a screen reader sees of a drawn window: an accessible object (MSAA, which
 * UI Automation reads too) whose children are the parts of the last layout, text
 * included, each with its name, role, state, value and place. */
#include "view_private.h"

#include <initguid.h>
#include <oleacc.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    IAccessible iface;
    LONG refs;
    view *v;                    /* NULL once the window is gone */
} object;

static object *of(IAccessible *i) { return (object *)i; }

/* Child ids count from 1; 0 is the window itself. NULL when there is none such. */
static const part *child(object *o, VARIANT which, int *index)
{
    const part *parts;
    int n = o->v ? view_parts(o->v, &parts) : 0;
    if (which.vt != VT_I4 || which.lVal < 1 || which.lVal > n) return NULL;
    if (index) *index = (int)which.lVal - 1;
    return &parts[which.lVal - 1];
}

static bool is_self(VARIANT which) { return which.vt == VT_I4 && which.lVal == CHILDID_SELF; }

static HRESULT text(const char *s, BSTR *out)
{
    *out = NULL;
    if (!s || !s[0]) return S_FALSE;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    *out = SysAllocStringLen(NULL, (UINT)(n - 1));
    if (!*out) return E_OUTOFMEMORY;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, *out, n);
    return S_OK;
}

static HRESULT number(LONG v, VARIANT *out)
{
    out->vt = VT_I4;
    out->lVal = v;
    return S_OK;
}

/* ------------------------------------------------------------------ IUnknown, IDispatch */

static HRESULT STDMETHODCALLTYPE query(IAccessible *i, REFIID id, void **out)
{
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDispatch) || IsEqualIID(id, &IID_IAccessible)) {
        *out = i;
        InterlockedIncrement(&of(i)->refs);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE add_ref(IAccessible *i) { return (ULONG)InterlockedIncrement(&of(i)->refs); }

static ULONG STDMETHODCALLTYPE release(IAccessible *i)
{
    LONG n = InterlockedDecrement(&of(i)->refs);
    if (!n) free(i);
    return (ULONG)n;
}

static HRESULT STDMETHODCALLTYPE type_count(IAccessible *i, UINT *n) { (void)i; *n = 0; return S_OK; }

static HRESULT STDMETHODCALLTYPE type_info(IAccessible *i, UINT n, LCID l, ITypeInfo **t)
{
    (void)i; (void)n; (void)l;
    *t = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE ids_of(IAccessible *i, REFIID r, LPOLESTR *names, UINT n, LCID l, DISPID *d)
{
    (void)i; (void)r; (void)names; (void)n; (void)l; (void)d;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE invoke(IAccessible *i, DISPID d, REFIID r, LCID l, WORD f, DISPPARAMS *p, VARIANT *v,
                                        EXCEPINFO *e, UINT *a)
{
    (void)i; (void)d; (void)r; (void)l; (void)f; (void)p; (void)v; (void)e; (void)a;
    return E_NOTIMPL;
}

/* ------------------------------------------------------------------ IAccessible */

static HRESULT STDMETHODCALLTYPE get_parent(IAccessible *i, IDispatch **out)
{
    *out = NULL;
    if (!of(i)->v) return E_FAIL;
    return AccessibleObjectFromWindow(view_window(of(i)->v), (DWORD)OBJID_WINDOW, &IID_IAccessible, (void **)out);
}

static HRESULT STDMETHODCALLTYPE get_count(IAccessible *i, LONG *n)
{
    const part *p;
    *n = of(i)->v ? view_parts(of(i)->v, &p) : 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE get_child(IAccessible *i, VARIANT which, IDispatch **out)
{
    (void)i; (void)which;
    *out = NULL;
    return S_FALSE;             /* the children are parts of this object */
}

static HRESULT STDMETHODCALLTYPE get_name(IAccessible *i, VARIANT which, BSTR *out)
{
    const part *p = child(of(i), which, NULL);
    *out = NULL;
    if (is_self(which) && of(i)->v) return text(view_title(of(i)->v), out);
    return p ? text(p->name, out) : E_INVALIDARG;
}

static HRESULT STDMETHODCALLTYPE get_value(IAccessible *i, VARIANT which, BSTR *out)
{
    const part *p = child(of(i), which, NULL);
    *out = NULL;
    return p ? text(p->value, out) : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE no_text(IAccessible *i, VARIANT which, BSTR *out)
{
    (void)i; (void)which;
    *out = NULL;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE get_role(IAccessible *i, VARIANT which, VARIANT *out)
{
    static const LONG ROLE[] = {
        [PART_TEXT] = ROLE_SYSTEM_STATICTEXT, [PART_HEADING] = ROLE_SYSTEM_STATICTEXT, [PART_IMAGE] = ROLE_SYSTEM_GRAPHIC,
        [PART_BUTTON] = ROLE_SYSTEM_PUSHBUTTON, [PART_SWITCH] = ROLE_SYSTEM_CHECKBUTTON,
        [PART_CHECK] = ROLE_SYSTEM_CHECKBUTTON, [PART_SLIDER] = ROLE_SYSTEM_SLIDER, [PART_CHOICE] = ROLE_SYSTEM_COMBOBOX,
        [PART_ENTRY] = ROLE_SYSTEM_TEXT, [PART_TAB] = ROLE_SYSTEM_PAGETAB, [PART_SEGMENT] = ROLE_SYSTEM_RADIOBUTTON};
    const part *p = child(of(i), which, NULL);
    if (is_self(which)) return number(ROLE_SYSTEM_CLIENT, out);
    return p ? number(ROLE[p->role], out) : E_INVALIDARG;
}

static HRESULT STDMETHODCALLTYPE get_state(IAccessible *i, VARIANT which, VARIANT *out)
{
    int k;
    RECT r;
    const part *p = child(of(i), which, &k);
    if (is_self(which)) return number(STATE_SYSTEM_FOCUSABLE, out);
    if (!p) return E_INVALIDARG;
    LONG s = p->id ? STATE_SYSTEM_FOCUSABLE : STATE_SYSTEM_READONLY;
    if (p->disabled) s = STATE_SYSTEM_UNAVAILABLE;
    if (p->on) s |= p->role == PART_TAB ? STATE_SYSTEM_SELECTED : STATE_SYSTEM_CHECKED;
    if (view_focused(of(i)->v) == k) s |= STATE_SYSTEM_FOCUSED;
    if (!view_part_rect(of(i)->v, k, &r)) s |= STATE_SYSTEM_OFFSCREEN;
    return number(s, out);
}

static HRESULT STDMETHODCALLTYPE get_topic(IAccessible *i, BSTR *file, VARIANT which, LONG *topic)
{
    (void)i; (void)which;
    *file = NULL;
    *topic = 0;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE get_focus(IAccessible *i, VARIANT *out)
{
    out->vt = VT_EMPTY;
    int k = of(i)->v ? view_focused(of(i)->v) : -1;
    return k < 0 ? S_FALSE : number(k + 1, out);
}

static HRESULT STDMETHODCALLTYPE get_selection(IAccessible *i, VARIANT *out)
{
    (void)i;
    out->vt = VT_EMPTY;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE get_action(IAccessible *i, VARIANT which, BSTR *out)
{
    const part *p = child(of(i), which, NULL);
    *out = NULL;
    if (!p || !p->id || p->role == PART_SLIDER) return S_FALSE;
    return text(p->role == PART_SWITCH || p->role == PART_CHECK ? (p->on ? "Uncheck" : "Check") : "Press", out);
}

static HRESULT STDMETHODCALLTYPE select_it(IAccessible *i, LONG flags, VARIANT which)
{
    int k;
    if (!child(of(i), which, &k) || !(flags & SELFLAG_TAKEFOCUS)) return S_FALSE;
    view_focus_part(of(i)->v, k);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE location(IAccessible *i, LONG *x, LONG *y, LONG *w, LONG *h, VARIANT which)
{
    RECT r;
    int k;
    if (!of(i)->v) return E_FAIL;
    if (is_self(which)) {
        GetClientRect(view_window(of(i)->v), &r);
        MapWindowPoints(view_window(of(i)->v), NULL, (POINT *)&r, 2);
    } else {
        if (!child(of(i), which, &k)) return E_INVALIDARG;
        view_part_rect(of(i)->v, k, &r);
    }
    *x = r.left;
    *y = r.top;
    *w = r.right - r.left;
    *h = r.bottom - r.top;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE navigate(IAccessible *i, LONG dir, VARIANT from, VARIANT *out)
{
    LONG n = 0, to = 0;
    get_count(i, &n);
    out->vt = VT_EMPTY;
    if (is_self(from)) to = dir == NAVDIR_FIRSTCHILD ? 1 : dir == NAVDIR_LASTCHILD ? n : 0;
    else if (from.vt == VT_I4)
        to = dir == NAVDIR_NEXT || dir == NAVDIR_DOWN ? from.lVal + 1 : dir == NAVDIR_PREVIOUS || dir == NAVDIR_UP ? from.lVal - 1 : 0;
    return to >= 1 && to <= n ? number(to, out) : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE hit_test(IAccessible *i, LONG x, LONG y, VARIANT *out)
{
    const part *parts;
    POINT at = {x, y};
    RECT r = {0, 0, 0, 0};
    int n = of(i)->v ? view_parts(of(i)->v, &parts) : 0;
    out->vt = VT_EMPTY;
    for (int k = n - 1; k >= 0; k--)
        if (view_part_rect(of(i)->v, k, &r) && PtInRect(&r, at)) return number(k + 1, out);
    if (!n) return S_FALSE;
    location(i, &r.left, &r.top, &r.right, &r.bottom, (VARIANT){.vt = VT_I4, .lVal = CHILDID_SELF});
    r.right += r.left;
    r.bottom += r.top;
    return PtInRect(&r, at) ? number(CHILDID_SELF, out) : S_FALSE;
}

/* Later, on the window's own time: acting may open a menu or a dialog, and the
 * screen reader waits for this call. */
static HRESULT STDMETHODCALLTYPE do_action(IAccessible *i, VARIANT which)
{
    int k;
    const part *p = child(of(i), which, &k);
    if (!p || !p->id || p->disabled) return DISP_E_MEMBERNOTFOUND;
    PostMessageW(view_window(of(i)->v), VIEW_WM_USE, (WPARAM)k, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE put_text(IAccessible *i, VARIANT which, BSTR s)
{
    (void)i; (void)which; (void)s;
    return DISP_E_MEMBERNOTFOUND;
}

static IAccessibleVtbl TABLE = {
    query, add_ref, release, type_count, type_info, ids_of, invoke, get_parent, get_count, get_child, get_name, get_value,
    no_text, get_role, get_state, no_text, get_topic, no_text, get_focus, get_selection, get_action, select_it, location,
    navigate, hit_test, do_action, put_text, put_text,
};

LRESULT access_object(view *v, HWND w, WPARAM wp)
{
    (void)w;
    object *o = v->access;
    if (!o) {
        o = calloc(1, sizeof *o);
        if (!o) return 0;
        o->iface.lpVtbl = &TABLE;
        o->refs = 1;
        o->v = v;
        v->access = o;
    }
    return LresultFromObject(&IID_IAccessible, wp, (IUnknown *)&o->iface);
}

void access_forget(view *v)
{
    object *o = v->access;
    if (!o) return;
    v->access = NULL;
    o->v = NULL;                /* a screen reader may hold on to it for a while */
    release(&o->iface);
}
