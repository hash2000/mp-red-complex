#pragma once
#include <QString>
#include <QVariant>
#include <QVector>

struct EffectiveRights;

/// Тип значения права.
enum class RightType {
	Bool,
	Integer,
	Set,   ///< QStringList
};

/// Право, объявленное классом документа.
struct RightDeclaration {
	QString key;
	RightType type = RightType::Bool;
	QVariant defaultValue;
	QString title;
	bool itemScoped = false;   ///< допустимо ли правило на конкретный объект
};

/// Интерфейс класса документа: какие права он объявляет и как применяет
/// эффективные права к своему поведению.
class IAccessRules {
public:
	virtual ~IAccessRules() = default;
	virtual QVector<RightDeclaration> rights() const = 0;
	virtual bool applyEffective(const EffectiveRights& rights) = 0;
};
