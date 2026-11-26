#pragma once

#include <QString>
#include <QStringList>
#include <QSize>
#include <QVariant>
#include <QVariantHash>

// Command channel from a viewer back to the host (ViewerBase::sigCommand).
// 0..8 act on the current window; >= 9 replace what the window shows
// (VCT_LoadWindowWithNewPath is pinned to 10 to reserve room below it).
enum ViewCommandType : int {
    // ViewerBase::load() emits VCV_Loading; only the loading viewer's state changes apply.
    VCT_StateChange = 0,        // ViewCommandValue_StateChange
    VCT_OpenByDefaultSoftware,  // const QString& path
    VCT_RevealInExplorer,       // const QString& path
    VCT_AppendProperty,         // const QVector<QPair<QString, QString>>&

    VCT_WiggleWindow,
    // Total window size in device pixels (including chrome); keeps window center.
    VCT_ResizeWindow,           // const QSize& size
    VCT_HideWindow,

    VCT_ShowToastMsg,           // const QString& msg
    VCT_HideToastMsg,

    // Re-selects a viewer for another path while keeping the current session's source identity.
    // the file property remains the same
    VCT_LoadViewerWithNewPath,  // const QString& path
    // Full window reload; rebuilds the session and source identity.
    // the file property changes
    VCT_LoadWindowWithNewPath = 10,  // const QString& path

    // Switches the current file to viewer_name; unknown names fall back to the property-only viewer.
    VCT_LoadViewerWithNewType,  // const QString& viewer_name

    VCT_LoadSeparated,  // const QString& path

    // QVariantMap{
    //  {"viewer": target viewer name},
    //  {"context": QVariantMap data passed to the target viewer}
    // }
    // Like VCT_LoadViewerWithNewType, plus one-shot "context" delivered as kKeyViewerContext.
    VCT_LoadViewerWithContext,

    // --------------------
    VCT_Reserved_Max = 999
};

enum ViewCommandValue_StateChange : uchar {
    // VCV_None = 0,
    VCV_Loading,  // Emitted by ViewerBase::load() before loadImpl()
    VCV_Loaded,   // Content ready and getContentSize() is final; triggers sizing/show
    VCV_Error     // Load failed; host falls back to previous viewer or error page
};

namespace ViewOptionsKeys {
// Standard keys in ViewOptions::property() / ViewOptionsPrivate::extras.
// Read via: options->property(ViewOptionsKeys::kKey...).to<Type>()
//
// Keys may be absent on older hosts; fall back to typed defaults.
// All sizes are in device pixels.

// bool: true for the main preview window; false for separated and pinned windows.
inline constexpr const char *kKeyIsMainWnd = "is_main_wnd";

// int: host-assigned index of the hosting window (0 = main; unique only among live windows).
inline constexpr const char *kKeyWndIndex = "wnd_index";

// QSize: maximum content-area size (device pixels) for content-driven sizing.
inline constexpr const char *kKeySizeMax = "size_max_viewer";

// QSize: minimum content-area size (device pixels); empty means no extra viewer-specific content minimum.
inline constexpr const char *kKeySizeMin = "size_min_viewer";

// QSize: predetermined final content-area size (device pixels) when window size is fixed
// before load (Fixed policy, locked/fullscreen window, or pending IPC rect/fullscreen).
// Invalid/empty for content-driven sizing (Auto/AutoBounded). Overrides kKeySizeMax / kKeySizeMin when valid.
inline constexpr const char *kKeySizeTarget = "size_target_viewer";

// QVariantMap: host-populated plugin metadata for Legacy-contract DLL plugins (unset for canonical packages).
inline constexpr const char *kKeyPluginMeta = "plugin_meta";

// int: negotiated preview plugin interface version (e.g. 2 or 3) for Legacy-contract DLL plugins (unset for canonical packages).
inline constexpr const char *kKeyPluginVersion = "plugin_version";

// QStringList: configured command-line arguments for Legacy-contract DLL plugins (unset for canonical packages).
inline constexpr const char *kKeyPluginCmd = "plugin_cmd";

// QVariantMap: optional one-shot context passed via VCT_LoadViewerWithContext (not inherited by nested options).
inline constexpr const char *kKeyViewerContext = "viewer_context";
}  // namespace ViewOptionsKeys

// Private implementation (inline, header-only).
// Kept separate so ViewOptions keeps a stable ABI across host and plugins; add optional data to extras.
class ViewOptionsPrivate {
public:
    ViewOptionsPrivate() = default;

    ViewOptionsPrivate(const ViewOptionsPrivate &other)
        : path(other.path),
          suffix(other.suffix),
          viewer_type(other.viewer_type),
          theme(other.theme),
          dpr(other.dpr),
          extras(other.extras)
    {
    }

    QString path;
    QString suffix;
    QString viewer_type;
    int theme = -1;
    qreal dpr = 1.0;
    QVariantHash extras;
};

// Host-owned snapshot of one load request, passed as a borrowed pointer for the viewer's lifetime.
// Do not copy by value: the implicit copy copies raw d_ptr, which dangles after host teardown.
class ViewOptions {
public:
    ViewOptions() = default;

    // Core field accessors
    // Resolved path to load (for an archive entry, the resolved entry path rather than the container).
    QString path() const
    {
        return d_ptr->path;
    }
    void setPath(const QString &path)
    {
        d_ptr->path = path;
    }

    // Lowercase extension used for selection; may come from MIME detection when the name has no extension.
    QString suffix() const
    {
        return d_ptr->suffix;
    }
    void setSuffix(const QString &suffix)
    {
        d_ptr->suffix = suffix;
    }

    // Registered viewer identifier selected by the host (built-in name, plugin manifest id, or legacy plugin name).
    QString viewerType() const
    {
        return d_ptr->viewer_type;
    }
    void setViewerType(const QString &type)
    {
        d_ptr->viewer_type = type;
    }

    // 0 = light, 1 = dark, -1 = unresolved when built (ViewerBase::updateTheme() delivers updates).
    int theme() const
    {
        return d_ptr->theme;
    }
    void setTheme(int theme)
    {
        d_ptr->theme = theme;
    }

    // Physical scale factor (96 DPI = 1.0); Seer disables Qt high-DPI scaling, so devicePixelRatioF() stays 1.
    qreal dpr() const
    {
        return d_ptr->dpr;
    }
    void setDpr(qreal dpr)
    {
        d_ptr->dpr = dpr;
    }

    // Extension field accessors (Property Bag)
    QVariant property(const QString &key,  // ViewOptionsKeys
                      const QVariant &defaultValue = {}) const
    {
        return d_ptr->extras.value(key, defaultValue);
    }
    // Host-side setter used to seed the property bag before load().
    void setProperty(const QString &key, const QVariant &value)
    {
        d_ptr->extras[key] = value;
    }
    bool hasProperty(const QString &key) const
    {
        return d_ptr->extras.contains(key);
    }
    void removeProperty(const QString &key)
    {
        d_ptr->extras.remove(key);
    }
    QStringList propertyKeys() const
    {
        return d_ptr->extras.keys();
    }

    // Managed by host-side inline factories without exported symbols; opaque to viewers (never delete).
    ViewOptionsPrivate *d_ptr = nullptr;
};
