#pragma once

#include <QBoxLayout>
#include <QDebug>
#include <QVBoxLayout>
#include <QWidget>
#include <chrono>

#include "viewoption.h"

// Private implementation (inline, header-only)
class ViewerBasePrivate {
public:
    // Borrowed; outlives this viewer.
    const ViewOptions *options = nullptr;
    std::chrono::high_resolution_clock::time_point elapsed;
    QVBoxLayout *layout = nullptr;

    ViewerBasePrivate() : layout(new QVBoxLayout()) {}
    ~ViewerBasePrivate()
    {
        delete layout;
    }
};

// Base class for in-process preview plugins (exported via ViewerPluginInterface).
//
// Host-driven lifecycle (one viewer per file, never reused for another path):
//   1. ViewerPluginInterface::createViewer() creates the instance.
//   2. load() stores ViewOptions, emits VCV_Loading, and calls loadImpl() on the GUI thread.
//   3. Viewer emits VCT_StateChange(VCV_Loaded or VCV_Error) when ready.
//   4. Host reads getContentSize(), sizes/shows the window, then calls loadFileInfo().
//   5. updateTheme() / updateDPR() arrive on window changes, even while hidden.
//   6. Host deletes the viewer before loading the next file.
class ViewerBase : public QWidget {
    Q_OBJECT
public:
    explicit ViewerBase(QWidget *parent = nullptr)
        : QWidget(parent), d_ptr(new ViewerBasePrivate())
    {
        setLayout(d_ptr->layout);
        d_ptr->layout->setSpacing(0);
        d_ptr->layout->setContentsMargins(0, 0, 0, 0);

        connect(this, &ViewerBase::sigCommand, this,
                [this](auto t, const auto &v) {
                    if (t != VCT_StateChange || v.toInt() != VCV_Loaded) {
                        return;
                    }
                    auto end_time = std::chrono::high_resolution_clock::now();
                    auto duration
                        = std::chrono::duration_cast<std::chrono::milliseconds>(
                            end_time - d_ptr->elapsed);
                    qDebug() << "[wnd] [timer] elapsed:" << this
                             << duration.count() << "ms";
                });
    }

    // Borrowing load interface (called once by the host before show).
    // Add viewer-specific controls to layout_control_bar; do not reparent host chrome.
    void load(QHBoxLayout *layout_control_bar, const ViewOptions *ctx)
    {
        emit sigCommand(VCT_StateChange, VCV_Loading);

        d_ptr->elapsed = std::chrono::high_resolution_clock::now();
        d_ptr->options = ctx;

        qDebug() << "[wnd] [timer] started:" << this << ctx->theme()
                 << ctx->dpr();

        loadImpl(d_ptr->layout, layout_control_bar);
    }

    // Viewer display/diagnostic name (must be non-empty).
    virtual QString name() const         = 0;
    // Natural content size in device pixels, final when VCV_Loaded is emitted.
    virtual QSize getContentSize() const = 0;

    // Called on the GUI thread once current; use for VCT_AppendProperty (keep non-blocking).
    virtual void loadFileInfo() {}
    virtual void onCopyTriggered() {}
    // dpr = physical scale (96 DPI = 1.0); Seer disables Qt high-DPI scaling, so devicePixelRatioF() stays 1.
    virtual void updateDPR(qreal /*dpr*/) {}
    // 0 = light, 1 = dark
    virtual void updateTheme(int /*theme*/) {}

    // Command channel back to the host. Commands from an inactive viewer are ignored;
    // load commands run asynchronously, so this viewer may be destroyed before they execute.
    Q_SIGNAL void sigCommand(int view_command_type, const QVariant &data = {});

protected:
    // Protected to prevent stack allocation or direct delete via ViewerBase*;
    // the host deletes viewers through QWidget/QObject ownership.
    virtual ~ViewerBase()
    {
        delete d_ptr;
    }

    // Populate layout_content (owned by this viewer) and optional layout_control_bar.
    virtual void loadImpl(QBoxLayout *layout_content,
                          QHBoxLayout *layout_control_bar)
        = 0;

    // Access borrowed ViewOptions (valid from load() until destruction).
    const ViewOptions *options() const
    {
        return d_ptr->options;
    }

private:
    ViewerBasePrivate *d_ptr;
};

// Factory exported by the plugin. Return a fresh instance per call, or nullptr on failure.
class ViewerPluginInterface {
public:
    virtual ~ViewerPluginInterface()                            = default;
    virtual ViewerBase *createViewer(QWidget *parent = nullptr) = 0;
};

// Must match the ViewerBase ABI this plugin was compiled against; host adapts older v2 plugins.
#define ViewerPluginInterface_iid "seer.plugin.interface.preview/3"
Q_DECLARE_INTERFACE(ViewerPluginInterface, ViewerPluginInterface_iid)
