#pragma once
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/access/i_access_rules.h"

#include <QString>
#include <QVector>

/// Объявления прав для классов документов CollabModule.
namespace DocumentRights {

QVector<RightDeclaration> declarationsFor(const QString& documentClass);
QString viewKey(const QString& documentClass);
QString editKey(const QString& documentClass);
QVector<RightDeclaration> whiteboardDeclarations();
QVector<RightDeclaration> textDeclarations();

} // namespace DocumentRights

/// Класс collab-whiteboard: объявляет права доски и хранит применённые.
class WhiteboardAccessRules final : public IAccessRules {
public:
	QVector<RightDeclaration> rights() const override;
	bool applyEffective(const EffectiveRights& rights) override;
	const EffectiveRights& effective() const;

private:
	EffectiveRights applied;
};
