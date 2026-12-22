#pragma once
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include <memory>

class Resources;
class Controllers;

class ApplicationController : public DocumentsUiController {
Q_OBJECT
public:
	ApplicationController(Resources* resources, QObject* parent = nullptr);
	~ApplicationController();

	ServicesRegistry* services() const override;
	CommandProcessor* commandProcessor() const override;

private:
	void initContext() override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
