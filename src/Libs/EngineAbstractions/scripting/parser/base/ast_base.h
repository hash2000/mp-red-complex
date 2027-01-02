#pragma once
#include "Libs/EngineAbstractions/scripting/parser/i_ast.h"
#include <QVariantMap>
#include <memory>
#include <vector>

class AstBase : public IAst {
public:
	AstBase();
	~AstBase() override;

	void setLocation(const SourceLocation& loc) override;
	SourceLocation location() const override;

	void setParameter(const QString& name, const QVariant& value, bool reset = true) override;
	QVariant parameter(const QString& name) const override;

	void setChild(const QString& type, IAstPtr child) override;
	void setChildren(const QString& type, const IAstCollection& children) override;
	size_t childTypesCount() const  override;
	std::list<QString> childTypes() const  override;
	IAstCollection children(const QString& type) const override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
