#pragma once

#include <QString>
#include <QStringList>
#include <QSize>
#include <QVariant>
#include <QVariantHash>

enum ViewCommandType : int {
    VCT_StateChange = 0,        // ViewCommandValue_StateChange
    VCT_OpenByDefaultSoftware,  // const QString& path
    VCT_RevealInExplorer,       // const QString& path
    VCT_AppendProperty,         // const QVector<QPair<QString, QString>>&

    VCT_WiggleWindow,
    VCT_ResizeWindow,
    VCT_HideWindow,

    VCT_ShowToastMsg,  // const QString& msg
    VCT_HideToastMsg,

    // the file property remains the same
    VCT_LoadViewerWithNewPath,  // const QString& path
    // the file property changes
    VCT_LoadWindowWithNewPath = 10,  // const QString& path

    VCT_LoadViewerWithNewType,  // const QString& viewer_name

    VCT_LoadSeparated,  // const QString& path

    // QVariantMap{
    //  {"viewer": target viewer name},
    //  {"context": QVariantMap data passed to the target viewer}
    // }
    VCT_LoadViewerWithContext,

    // --------------------
    VCT_Reserved_Max = 999
};

enum ViewCommandValue_StateChange : uchar {
    // VCV_None = 0,
    VCV_Loading,
    VCV_Loaded,
    VCV_Error
};

namespace ViewOptionsKeys {
// Standard keys stored in ViewOptions::property() / ViewOptionsPrivate::extras.
// Read via: options->property(ViewOptionsKeys::kKey...).to<Type>()

// bool: true if hosted in the main preview window; false for separated windows.
inline constexpr const char *kKeyIsMainWnd = "is_main_wnd";

// int: host-assigned index identifying the preview window hosting this viewer.
inline constexpr const char *kKeyWndIndex = "wnd_index";

// QSize: maximum content-area size (device pixels) for content-driven sizing.
inline constexpr const char *kKeySizeMax = "size_max_viewer";

// QSize: minimum content-area size (device pixels) for the viewer.
inline constexpr const char *kKeySizeMin = "size_min_viewer";

// QSize: predetermined final content-area size (device pixels) when the window
// size is already fixed before load (e.g. Fixed window-size policy, locked or
// fullscreen window, or pending IPC rect/fullscreen). Invalid/empty when window
// size is content-driven (Auto/AutoBounded). Use to decode or compute initial
// zoom for the final viewport and avoid a post-show resize jump.
inline constexpr const char *kKeySizeTarget = "size_target_viewer";

// QVariantMap: host-populated plugin metadata record for plugin-backed viewers.
inline constexpr const char *kKeyPluginMeta = "plugin_meta";

// int: preview plugin interface version negotiated by the host (e.g. 2, 3).
inline constexpr const char *kKeyPluginVersion = "plugin_version";

// QStringList: configured command-line arguments for plugin-backed viewers.
inline constexpr const char *kKeyPluginCmd = "plugin_cmd";

// QVariantMap: optional one-shot context passed via VCT_LoadViewerWithContext.
inline constexpr const char *kKeyViewerContext = "viewer_context";
}  // namespace ViewOptionsKeys

// Private implementation (inline, header-only)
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

class ViewOptions {
public:
    ViewOptions() = default;

    // Core field accessors
    QString path() const
    {
        return d_ptr->path;
    }
    void setPath(const QString &path)
    {
        d_ptr->path = path;
    }

    QString suffix() const
    {
        return d_ptr->suffix;
    }
    void setSuffix(const QString &suffix)
    {
        d_ptr->suffix = suffix;
    }

    QString viewerType() const
    {
        return d_ptr->viewer_type;
    }
    void setViewerType(const QString &type)
    {
        d_ptr->viewer_type = type;
    }

    int theme() const
    {
        return d_ptr->theme;
    }
    void setTheme(int theme)
    {
        d_ptr->theme = theme;
    }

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

    ViewOptionsPrivate *d_ptr = nullptr;
};
