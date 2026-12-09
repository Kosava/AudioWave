// cpp/tests/gui/plugins/hello.cpp
// Testni korisnički plugin (deljena biblioteka), kao HELLO u tests/test_plugins.py. Gradi se u dve
// verzije (HELLO_VERSION "one" i "two") za proveru Reload-a. Stanje javlja preko statusne trake,
// pa test ne mora da zna njegove klase.
#include <stdexcept>

#include <QObject>

#include <audiowave/plugin_api.h>

namespace {

using namespace aw::plugin;

class HelloPlugin : public Plugin {
public:
    void activate(Context& ctx) override {
        ctx_ = &ctx;
        ActionOptions options;
        options.shortcut = QStringLiteral("Ctrl+Alt+H");
        ctx.addAction(QStringLiteral("Say Hello"), [this] {
            ++clicks_;
            ctx_->showStatus(QStringLiteral("Hello %1 (%2)").arg(QStringLiteral(HELLO_VERSION)).arg(clicks_));
        }, options);
        ctx.addAction(QStringLiteral("Crash"), [] { throw std::runtime_error("division by zero"); });
        ctx.onStateChanged([this](const QString& state) { ctx_->showStatus(QStringLiteral("state ") + state); });
    }

private:
    Context* ctx_ = nullptr;
    int clicks_ = 0;
};

}  // namespace

class HelloFactory : public QObject, public aw::plugin::PluginFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID AudioWavePluginFactory_iid)
    Q_INTERFACES(aw::plugin::PluginFactory)

public:
    aw::plugin::Plugin* create() override { return new HelloPlugin; }
};

#include "hello.moc"
