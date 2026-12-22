#include "Libs/Collab/access/access_policy.h"

#include <QJsonArray>
#include <QMetaType>
#include <QStringList>

#include <cmath>
#include <limits>

namespace {

constexpr int kServiceRank = 0;
constexpr int kDocumentClassRank = 1;
constexpr int kDocumentRank = 2;
constexpr int kItemRank = 3;

bool fail(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
	return false;
}

bool isValidSubject(const QString& subject) {
	if (subject == QStringLiteral("all")) {
		return true;
	}
	return subject.startsWith(QStringLiteral("user:")) && subject.size() > 5;
}

int scopeRank(const QString& scope, QString* kind = nullptr) {
	if (scope == QStringLiteral("service")) {
		if (kind) {
			*kind = QStringLiteral("service");
		}
		return kServiceRank;
	}
	const struct {
		const char* prefix;
		int rank;
		const char* kind;
	} prefixes[] = {
		{ "docclass:", kDocumentClassRank, "docclass" },
		{ "doc:", kDocumentRank, "doc" },
		{ "item:", kItemRank, "item" },
	};
	for (const auto& prefix : prefixes) {
		const QString text = QString::fromLatin1(prefix.prefix);
		if (scope.startsWith(text) && scope.size() > text.size()) {
			if (kind) {
				*kind = QString::fromLatin1(prefix.kind);
			}
			return prefix.rank;
		}
	}
	return -1;
}

const RightDeclaration* findDeclaration(const QVector<RightDeclaration>& declarations,
	const QString& key) {
	for (const auto& declaration : declarations) {
		if (declaration.key == key) {
			return &declaration;
		}
	}
	return nullptr;
}

QVariant defaultValueFor(const RightDeclaration& declaration) {
	switch (declaration.type) {
	case RightType::Bool:
		return declaration.defaultValue.toBool();
	case RightType::Integer:
		return declaration.defaultValue.toInt();
	case RightType::Set:
		return declaration.defaultValue.toStringList();
	}
	return {};
}

bool isDenyValue(const QJsonValue& value) {
	if (value.isString()) {
		return value.toString() == QStringLiteral("deny");
	}
	if (value.isBool()) {
		return !value.toBool();
	}
	return false;
}

bool validateValue(const RightDeclaration& declaration, const QJsonValue& value,
	QString* error) {
	switch (declaration.type) {
	case RightType::Bool:
		if (value.isBool()) {
			return true;
		}
		if (value.isString() && (value.toString() == QStringLiteral("allow")
			|| value.toString() == QStringLiteral("deny"))) {
			return true;
		}
		return fail(error, QStringLiteral("Право %1 должно быть allow/deny.")
			.arg(declaration.key));
	case RightType::Integer:
		if (value.isDouble() && std::floor(value.toDouble()) == value.toDouble()) {
			return true;
		}
		return fail(error, QStringLiteral("Право %1 должно быть целым числом.")
			.arg(declaration.key));
	case RightType::Set:
		if (value.isString() && (value.toString() == QStringLiteral("allow")
			|| value.toString() == QStringLiteral("deny"))) {
			return true;
		}
		if (value.isArray()) {
			for (const auto& entry : value.toArray()) {
				if (!entry.isString()) {
					return fail(error, QStringLiteral("Право %1 должно быть набором строк.")
						.arg(declaration.key));
				}
			}
			return true;
		}
		return fail(error, QStringLiteral("Право %1 должно быть набором строк.")
			.arg(declaration.key));
	}
	return false;
}

QVariant convertEffective(const RightDeclaration& declaration,
	const QJsonValue& value) {
	const QVariant fallback = defaultValueFor(declaration);
	switch (declaration.type) {
	case RightType::Bool:
		if (value.isBool()) {
			return value.toBool();
		}
		if (value.isString()) {
			if (value.toString() == QStringLiteral("allow")) {
				return true;
			}
			if (value.toString() == QStringLiteral("deny")) {
				return false;
			}
		}
		return fallback;
	case RightType::Integer:
		if (value.isDouble()) {
			return static_cast<int>(value.toDouble());
		}
		return fallback;
	case RightType::Set:
		if (value.isArray()) {
			QStringList result;
			for (const auto& entry : value.toArray()) {
				if (entry.isString()) {
					result.append(entry.toString());
				}
			}
			return result;
		}
		if (value.isString() && value.toString() == QStringLiteral("deny")) {
			return QStringList();
		}
		return fallback;
	}
	return fallback;
}

bool subjectMatches(const QString& ruleSubject, const QString& subject) {
	if (ruleSubject == QStringLiteral("all")) {
		return true;
	}
	return subject != QStringLiteral("all") && ruleSubject == subject;
}

int ruleScopeRank(const QString& scope, const QString& documentClass,
	const QString& documentId, const QString& itemId) {
	if (scope == QStringLiteral("service")) {
		return kServiceRank;
	}
	if (!documentClass.isEmpty()
		&& scope == QStringLiteral("docclass:") + documentClass) {
		return kDocumentClassRank;
	}
	if (!documentId.isEmpty() && scope == QStringLiteral("doc:") + documentId) {
		return kDocumentRank;
	}
	if (!itemId.isEmpty() && scope == QStringLiteral("item:") + itemId) {
		return kItemRank;
	}
	return -1;
}

QVariant effectiveValue(const QVector<AccessRule>& entries,
	const QString& subject, const RightDeclaration& declaration,
	const QString& documentClass, const QString& documentId, const QString& itemId) {
	const AccessRule* best = nullptr;
	int bestScore = -1;
	for (const auto& rule : entries) {
		if (rule.key != declaration.key || !subjectMatches(rule.subject, subject)) {
			continue;
		}
		const int scope = ruleScopeRank(rule.scope, documentClass, documentId, itemId);
		if (scope < 0) {
			continue;
		}
		const int subjectRank = rule.subject == QStringLiteral("all") ? 0 : 1;
		const int score = subjectRank * 10 + scope;
		if (score > bestScore) {
			best = &rule;
			bestScore = score;
		}
		else if (score == bestScore && isDenyValue(rule.value)
			&& !isDenyValue(best->value)) {
			best = &rule;
		}
	}
	if (!best) {
		return defaultValueFor(declaration);
	}
	return convertEffective(declaration, best->value);
}

QJsonValue jsonForVariant(const QVariant& value) {
	const int type = value.metaType().id();
	if (type == QMetaType::Bool) {
		return QJsonValue(value.toBool());
	}
	if (type == QMetaType::Int || type == QMetaType::LongLong
		|| type == QMetaType::UInt || type == QMetaType::ULongLong) {
		return QJsonValue(static_cast<qint64>(value.toLongLong()));
	}
	if (type == QMetaType::QStringList) {
		return QJsonArray::fromStringList(value.toStringList());
	}
	return QJsonValue(value.toString());
}

QVariant variantFromJson(const QJsonValue& value) {
	if (value.isBool()) {
		return value.toBool();
	}
	if (value.isDouble()) {
		const double number = value.toDouble();
		if (std::floor(number) == number
			&& number >= std::numeric_limits<int>::min()
			&& number <= std::numeric_limits<int>::max()) {
			return static_cast<int>(number);
		}
		return number;
	}
	if (value.isString()) {
		return value.toString();
	}
	if (value.isArray()) {
		QStringList result;
		for (const auto& entry : value.toArray()) {
			if (entry.isString()) {
				result.append(entry.toString());
			}
		}
		return result;
	}
	return {};
}

bool validateRule(const AccessRule& rule,
	const QVector<RightDeclaration>& declarations, QString* error) {
	if (!isValidSubject(rule.subject)) {
		return fail(error, QStringLiteral("Некорректный субъект права: %1.")
			.arg(rule.subject));
	}
	QString kind;
	if (scopeRank(rule.scope, &kind) < 0) {
		return fail(error, QStringLiteral("Некорректная область права: %1.")
			.arg(rule.scope));
	}
	if (rule.key.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У правила права пустой ключ."));
	}
	const RightDeclaration* declaration = findDeclaration(declarations, rule.key);
	if (!declaration) {
		return fail(error, QStringLiteral("Неизвестное право: %1.").arg(rule.key));
	}
	if (kind == QStringLiteral("item") && !declaration->itemScoped) {
		return fail(error, QStringLiteral("Право %1 нельзя задать на объект.")
			.arg(rule.key));
	}
	return validateValue(*declaration, rule.value, error);
}

} // namespace

QJsonObject AccessRule::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("subject"), subject);
	object.insert(QStringLiteral("scope"), scope);
	object.insert(QStringLiteral("key"), key);
	object.insert(QStringLiteral("value"), value);
	return object;
}

std::optional<AccessRule> AccessRule::fromJson(const QJsonObject& object,
	QString* error) {
	AccessRule rule;
	rule.subject = object.value(QStringLiteral("subject")).toString();
	rule.scope = object.value(QStringLiteral("scope")).toString();
	rule.key = object.value(QStringLiteral("key")).toString();
	rule.value = object.value(QStringLiteral("value"));

	if (!isValidSubject(rule.subject)) {
		fail(error, QStringLiteral("Некорректный субъект права: %1.").arg(rule.subject));
		return std::nullopt;
	}
	if (scopeRank(rule.scope) < 0) {
		fail(error, QStringLiteral("Некорректная область права: %1.").arg(rule.scope));
		return std::nullopt;
	}
	if (rule.key.trimmed().isEmpty()) {
		fail(error, QStringLiteral("У правила права пустой ключ."));
		return std::nullopt;
	}
	if (rule.value.isUndefined() || rule.value.isNull()) {
		fail(error, QStringLiteral("У правила права нет значения."));
		return std::nullopt;
	}
	return rule;
}

bool EffectiveRights::allowed(const QString& key, bool fallback) const {
	return values.value(key, fallback).toBool();
}

QVariant EffectiveRights::value(const QString& key, const QVariant& fallback) const {
	return values.value(key, fallback);
}

QVariant EffectiveRights::itemValue(const QString& itemId, const QString& key,
	const QVariant& fallback) const {
	const auto item = items.constFind(itemId);
	if (item != items.constEnd() && item->contains(key)) {
		return item->value(key);
	}
	return values.value(key, fallback);
}

QJsonObject EffectiveRights::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	object.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));

	QJsonArray rightsArray;
	QStringList keys = values.keys();
	keys.sort();
	for (const auto& key : keys) {
		QJsonObject entry;
		entry.insert(QStringLiteral("key"), key);
		entry.insert(QStringLiteral("value"), jsonForVariant(values.value(key)));
		rightsArray.append(entry);
	}
	object.insert(QStringLiteral("rights"), rightsArray);

	QJsonObject itemsObject;
	QStringList itemIds = items.keys();
	itemIds.sort();
	for (const auto& itemId : itemIds) {
		QJsonArray itemArray;
		QStringList itemKeys = items.value(itemId).keys();
		itemKeys.sort();
		for (const auto& key : itemKeys) {
			QJsonObject entry;
			entry.insert(QStringLiteral("key"), key);
			entry.insert(QStringLiteral("value"),
				jsonForVariant(items.value(itemId).value(key)));
			itemArray.append(entry);
		}
		itemsObject.insert(itemId, itemArray);
	}
	object.insert(QStringLiteral("items"), itemsObject);
	return object;
}

std::optional<EffectiveRights> EffectiveRights::fromJson(const QJsonObject& object,
	QString* error) {
	auto failJson = [error](const QString& message) {
		if (error) {
			*error = message;
		}
	};

	const qint64 revision = object.value(QStringLiteral("revision")).toInteger(0);
	const qint64 epoch = object.value(QStringLiteral("epoch")).toInteger(0);
	if (revision < 0 || epoch < 0) {
		failJson(QStringLiteral("Ревизия или эпоха прав отрицательна."));
		return std::nullopt;
	}

	const QJsonValue rightsValue = object.value(QStringLiteral("rights"));
	if (!rightsValue.isArray()) {
		failJson(QStringLiteral("В правах нет массива rights."));
		return std::nullopt;
	}

	EffectiveRights rights;
	rights.revision = static_cast<quint64>(revision);
	rights.epoch = static_cast<quint64>(epoch);

	const auto readEntries = [&failJson](const QJsonArray& array,
		QHash<QString, QVariant>* target) {
		for (const auto& value : array) {
			if (!value.isObject()) {
				failJson(QStringLiteral("Право должно быть объектом."));
				return false;
			}
			const QJsonObject entry = value.toObject();
			const QString key = entry.value(QStringLiteral("key")).toString();
			if (key.isEmpty()) {
				failJson(QStringLiteral("У права нет ключа."));
				return false;
			}
			if (target->contains(key)) {
				failJson(QStringLiteral("Право повторяется: %1.").arg(key));
				return false;
			}
			target->insert(key, variantFromJson(entry.value(QStringLiteral("value"))));
		}
		return true;
	};

	if (!readEntries(rightsValue.toArray(), &rights.values)) {
		return std::nullopt;
	}

	const QJsonValue itemsValue = object.value(QStringLiteral("items"));
	if (!itemsValue.isUndefined() && !itemsValue.isObject()) {
		failJson(QStringLiteral("items должен быть объектом."));
		return std::nullopt;
	}
	const QJsonObject itemsObject = itemsValue.toObject();
	for (auto it = itemsObject.constBegin(); it != itemsObject.constEnd(); ++it) {
		if (!it.value().isArray()) {
			failJson(QStringLiteral("Права объекта %1 должны быть массивом.").arg(it.key()));
			return std::nullopt;
		}
		QHash<QString, QVariant> item;
		if (!readEntries(it.value().toArray(), &item)) {
			return std::nullopt;
		}
		rights.items.insert(it.key(), item);
	}
	return rights;
}

quint64 AccessPolicy::revision() const {
	return policyRevision;
}

const QVector<AccessRule>& AccessPolicy::rules() const {
	return entries;
}

bool AccessPolicy::setRule(const AccessRule& rule,
	const QVector<RightDeclaration>& declarations, QString* error) {
	if (!validateRule(rule, declarations, error)) {
		return false;
	}

	for (auto& existing : entries) {
		if (existing.subject == rule.subject && existing.scope == rule.scope
			&& existing.key == rule.key) {
			if (existing.value == rule.value) {
				return true;
			}
			existing.value = rule.value;
			policyRevision++;
			return true;
		}
	}

	if (entries.size() >= kMaxRules) {
		return fail(error, QStringLiteral("Слишком много правил доступа (максимум %1).")
			.arg(kMaxRules));
	}
	entries.append(rule);
	policyRevision++;
	return true;
}

bool AccessPolicy::removeRule(const QString& subject, const QString& scope,
	const QString& key) {
	for (int index = 0; index < entries.size(); index++) {
		const auto& rule = entries.at(index);
		if (rule.subject != subject || rule.scope != scope || rule.key != key) {
			continue;
		}
		entries.removeAt(index);
		policyRevision++;
		return true;
	}
	return false;
}

bool AccessPolicy::validate(const QVector<RightDeclaration>& declarations,
	QString* error) const {
	for (const auto& rule : entries) {
		if (!validateRule(rule, declarations, error)) {
			return false;
		}
	}
	return true;
}

void AccessPolicy::clear() {
	entries.clear();
	policyRevision = 0;
}

void AccessPolicy::setRevision(quint64 revision) {
	policyRevision = revision;
}

EffectiveRights AccessPolicy::effective(const QString& subject,
	const QVector<RightDeclaration>& declarations, const QString& documentClass,
	const QString& documentId, const QString& itemId) const {
	EffectiveRights result;
	result.revision = policyRevision;
	for (const auto& declaration : declarations) {
		result.values.insert(declaration.key,
			effectiveValue(entries, subject, declaration, documentClass,
				documentId, itemId));
	}
	return result;
}

EffectiveRights AccessPolicy::effectiveForDocument(const QString& subject,
	const QVector<RightDeclaration>& declarations, const QString& documentClass,
	const QString& documentId) const {
	EffectiveRights result = effective(subject, declarations, documentClass,
		documentId);

	QStringList itemIds;
	for (const auto& rule : entries) {
		if (!rule.scope.startsWith(QStringLiteral("item:"))
			|| !subjectMatches(rule.subject, subject)) {
			continue;
		}
		const QString itemId = rule.scope.mid(5);
		if (!itemId.isEmpty() && !itemIds.contains(itemId)) {
			itemIds.append(itemId);
		}
	}
	itemIds.sort();

	for (const auto& itemId : itemIds) {
		const EffectiveRights withItem = effective(subject, declarations,
			documentClass, documentId, itemId);
		QHash<QString, QVariant> overrides;
		for (auto it = withItem.values.constBegin(); it != withItem.values.constEnd();
			++it) {
			if (result.values.value(it.key()) != it.value()) {
				overrides.insert(it.key(), it.value());
			}
		}
		if (!overrides.isEmpty()) {
			result.items.insert(itemId, overrides);
		}
	}
	return result;
}

QJsonObject AccessPolicy::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(policyRevision)));
	QJsonArray rulesArray;
	for (const auto& rule : entries) {
		rulesArray.append(rule.toJson());
	}
	object.insert(QStringLiteral("rules"), rulesArray);
	return object;
}

std::optional<AccessPolicy> AccessPolicy::fromJson(const QJsonObject& object,
	QString* error) {
	const QJsonValue revisionValue = object.value(QStringLiteral("revision"));
	if (!revisionValue.isUndefined() && !revisionValue.isDouble()) {
		fail(error, QStringLiteral("Ревизия политики должна быть числом."));
		return std::nullopt;
	}
	const qint64 revision = revisionValue.toInteger(0);
	if (revision < 0) {
		fail(error, QStringLiteral("Ревизия политики не может быть отрицательной."));
		return std::nullopt;
	}

	const QJsonValue rulesValue = object.value(QStringLiteral("rules"));
	if (!rulesValue.isArray()) {
		fail(error, QStringLiteral("В политике нет массива rules."));
		return std::nullopt;
	}
	if (rulesValue.toArray().size() > kMaxRules) {
		fail(error, QStringLiteral("Слишком много правил доступа (максимум %1).")
			.arg(kMaxRules));
		return std::nullopt;
	}

	AccessPolicy policy;
	policy.policyRevision = static_cast<quint64>(revision);
	for (const auto& entry : rulesValue.toArray()) {
		if (!entry.isObject()) {
			fail(error, QStringLiteral("Правило доступа должно быть объектом."));
			return std::nullopt;
		}
		const auto rule = AccessRule::fromJson(entry.toObject(), error);
		if (!rule) {
			return std::nullopt;
		}
		for (const auto& existing : policy.entries) {
			if (existing.subject == rule->subject && existing.scope == rule->scope
				&& existing.key == rule->key) {
				fail(error, QStringLiteral("Правило доступа повторяется: %1 / %2 / %3.")
					.arg(rule->subject, rule->scope, rule->key));
				return std::nullopt;
			}
		}
		policy.entries.append(*rule);
	}
	return policy;
}
