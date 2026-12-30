#include "Executable/RedComplexLauncher/app_controller.h"
#include "Libs/DocumentsUI/application.h"

#include <QCoreApplication>
#include <QIcon>

#include <initializer_list>

class LauncherApplication : public Application {
public:
	~LauncherApplication() override;

protected:

	QString organizationName() const override {
		return "Hash2000";
	}
	QString organizationDomain() const override {
		return "ru.hash2000";
	}
	QString applicationName() const override {
		return "red-complex";
	}
	// Набор размеров совпадает с assets/app_icon.qrc: Qt берёт ближайший
	// размер под масштаб экрана, поэтому значок остаётся резким и в 100 %,
	// и в 150/200 %.
	QIcon applicationIcon() const override {
		QIcon icon;
		for (const int size : {16, 20, 24, 32, 40, 48, 64, 128, 256, 512}) {
			icon.addFile(QStringLiteral(":/icons/app-%1.png").arg(size));
		}
		return icon;
	}

	DocumentsUiController* buildCommandController(Resources* resources) override {
		appController = std::make_unique<ApplicationController>(resources);
		return appController.get();
	}

private:
	std::unique_ptr<ApplicationController> appController;
};

LauncherApplication::~LauncherApplication() = default;


int main(int argc, char *argv[]) {
	const auto application = std::make_unique<LauncherApplication>();
	return application->run(argc, argv);
}
