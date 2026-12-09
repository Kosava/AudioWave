// cpp/tests/gui/plugins/broken.cpp
// Testni plugin koji ne uspeva da se pokrene posle dodate stavke menija (stavka mora nestati).
#include <QObject>

#include <audiowave/plugin_api.h>

namespace {

class BrokenPlugin : public aw::plugin::Plugin {
public:
    void activate(aw::plugin::Context& ctx) override {
        ctx.addAction(QStringLiteral("Half Done"), [] {});
        throw aw::plugin::PluginError(QStringLiteral("Missing API key"));
    }
};

}  // namespace

class BrokenFactory : public QObject, public aw::plugin::PluginFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID AudioWavePluginFactory_iid)
    Q_INTERFACES(aw::plugin::PluginFactory)

public:
    aw::plugin::Plugin* create() override { return new BrokenPlugin; }
};

#include "broken.moc"
