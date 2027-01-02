#include "Libs/Engine/scripting/system_options/system_options_store.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"
#include "Libs/Resources/resources.h"

#include <yaml-cpp/yaml.h>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <optional>

namespace {

constexpr const char* kOptionsFileName = "options.yaml";

std::optional<QVariant> valueFor(const SystemOption& option,
	const YAML::Node& node) {
	if (!node || !node.IsScalar()) {
		return std::nullopt;
	}

	try {
		switch (option.type) {
		case SystemOptionType::Boolean:
			return QVariant(node.as<bool>());
		case SystemOptionType::Integer: {
			const int raw = node.as<int>();
			const int value = option.clampInt(raw);
			if (value != raw) {
				qWarning() << "SystemOptionsStore: option" << option.name
					<< "value" << raw << "is out of range, clamped to" << value;
			}
			return QVariant(value);
		}
		case SystemOptionType::Color:
		case SystemOptionType::Text:
			return QVariant(QString::fromStdString(node.as<std::string>()));
		case SystemOptionType::Enum: {
			const QString value = QString::fromStdString(node.as<std::string>());
			if (!option.values.contains(value)) {
				qWarning() << "SystemOptionsStore: unknown enum value" << value
					<< "for" << option.name;
				return std::nullopt;
			}
			return QVariant(value);
		}
		}
	}
	catch (const YAML::Exception& error) {
		qWarning() << "SystemOptionsStore: cannot read option" << option.name
			<< ":" << error.what();
	}
	return std::nullopt;
}

} // namespace

QString SystemOptionsStore::filePath(const Resources& resources) {
	const auto profile = resources.currentProfilePath();
	if (!profile) {
		return {};
	}
	return profile->filePath(QString::fromLatin1(kOptionsFileName));
}

bool SystemOptionsStore::load(const Resources& resources,
	const SystemOptionsRegistry& registry, CommandContext& context,
	const QStringList& excludedNames) {
	const QString path = filePath(resources);
	if (path.isEmpty() || !QFileInfo::exists(path)) {
		return true;
	}

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		qWarning() << "SystemOptionsStore: cannot open" << path;
		return false;
	}

	const QByteArray contents = file.readAll();
	file.close();
	if (file.error() != QFileDevice::NoError) {
		qWarning() << "SystemOptionsStore: cannot read" << path;
		return false;
	}

	YAML::Node root;
	try {
		root = YAML::Load(contents.toStdString());
	}
	catch (const YAML::Exception& error) {
		qWarning() << "SystemOptionsStore: invalid YAML in" << path << ":"
			<< error.what();
		return false;
	}

	if (root.IsNull()) {
		return true;
	}
	if (!root.IsMap()) {
		qWarning() << "SystemOptionsStore: options must be a map:" << path;
		return false;
	}

	for (const SystemOption& option : registry.options()) {
		if (excludedNames.contains(option.name)) {
			continue;
		}
		const YAML::Node node = root[option.name.toStdString()];
		const auto value = valueFor(option, node);
		if (!value) {
			continue;
		}
		if (!context.setVariable(option.name, *value)) {
			qWarning() << "SystemOptionsStore: cannot apply option" << option.name;
		}
	}
	return true;
}

bool SystemOptionsStore::save(const Resources& resources,
	const SystemOptionsRegistry& registry, const CommandContext& context) {
	const QString path = filePath(resources);
	if (path.isEmpty()) {
		return false;
	}

	YAML::Node root;
	for (const SystemOption& option : registry.options()) {
		const QVariant value = context.variable(option.name, option.defaultValue);
		switch (option.type) {
		case SystemOptionType::Boolean:
			root[option.name.toStdString()] = value.toBool();
			break;
		case SystemOptionType::Integer:
			root[option.name.toStdString()] = value.toInt();
			break;
		case SystemOptionType::Color:
		case SystemOptionType::Text:
		case SystemOptionType::Enum:
			root[option.name.toStdString()] = value.toString().toStdString();
			break;
		}
	}

	YAML::Emitter emitter;
	emitter << root;
	if (!emitter.good()) {
		qWarning() << "SystemOptionsStore: cannot serialize options";
		return false;
	}

	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		qWarning() << "SystemOptionsStore: cannot write" << path;
		return false;
	}
	file.write(emitter.c_str());
	file.write("\n");
	if (!file.commit()) {
		qWarning() << "SystemOptionsStore: cannot commit" << path;
		return false;
	}
	return true;
}
