#pragma once
#include "Libs/Collab/access/i_access_rules.h"

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVector>

#include <optional>

/// Одно правило политики: субъект, область, ключ и значение.
struct AccessRule {
	QString subject;   ///< "all" | "user:<userHash>"
	QString scope;     ///< "service" | "docclass:<class>" | "doc:<id>" | "item:<id>"
	QString key;
	QJsonValue value;  ///< "allow" | "deny" | типизированное значение

	QJsonObject toJson() const;
	static std::optional<AccessRule> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

/// Эффективные права пользователя: вычисленная карта ключ → значение.
struct EffectiveRights {
	quint64 revision = 0;
	quint64 epoch = 0;
	QHash<QString, QVariant> values;
	QHash<QString, QHash<QString, QVariant>> items;

	bool allowed(const QString& key, bool fallback = false) const;
	QVariant value(const QString& key, const QVariant& fallback = QVariant()) const;
	/// Значение на объекте; если отличия нет — значение документа.
	QVariant itemValue(const QString& itemId, const QString& key,
		const QVariant& fallback = QVariant()) const;

	QJsonObject toJson() const;
	static std::optional<EffectiveRights> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

/// Политика доступа: правила с ревизией. Наследование по ключам:
/// пользователь важнее `all`, item важнее документа, документа важнее сервиса;
/// явный запрет сильнее разрешения на одном уровне.
class AccessPolicy {
public:
	static constexpr int kMaxRules = 256;

	quint64 revision() const;
	const QVector<AccessRule>& rules() const;

	/// Добавить или заменить правило с проверкой по объявлениям прав.
	bool setRule(const AccessRule& rule,
		const QVector<RightDeclaration>& declarations,
		QString* error = nullptr);
	bool removeRule(const QString& subject, const QString& scope, const QString& key);
	bool validate(const QVector<RightDeclaration>& declarations,
		QString* error = nullptr) const;
	void clear();
	void setRevision(quint64 revision);

	/// Права на документ и необязательный объект.
	EffectiveRights effective(const QString& subject,
		const QVector<RightDeclaration>& declarations,
		const QString& documentClass = {},
		const QString& documentId = {},
		const QString& itemId = {}) const;

	/// Права на документ плюс отличия на объектах, для которых есть правила.
	EffectiveRights effectiveForDocument(const QString& subject,
		const QVector<RightDeclaration>& declarations,
		const QString& documentClass,
		const QString& documentId) const;

	QJsonObject toJson() const;
	static std::optional<AccessPolicy> fromJson(const QJsonObject& object,
		QString* error = nullptr);

private:
	QVector<AccessRule> entries;
	quint64 policyRevision = 0;
};
