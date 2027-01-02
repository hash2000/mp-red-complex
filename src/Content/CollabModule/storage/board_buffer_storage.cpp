#include "Content/CollabModule/storage/board_buffer_storage.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"

#include <QDebug>

#include <memory>

BoardBufferStorage::BoardBufferStorage(std::shared_ptr<CommandContext> context,
	QString bufferName)
	: _context(std::move(context))
	, _bufferName(bufferName.trimmed()) {
}

QString BoardBufferStorage::kind() const {
	return QStringLiteral("buffer");
}

QString BoardBufferStorage::location() const {
	return _bufferName;
}

bool BoardBufferStorage::save(const QByteArray& data, QString* error) {
	if (error) {
		error->clear();
	}
	if (!_context || _bufferName.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не задан буфер доски");
		}
		return false;
	}

	auto buffer = _context->buffer(_bufferName);
	if (!buffer) {
		buffer = std::make_shared<ContextBuffer>();
		buffer->setMimeTypes({ QStringLiteral("application/json") });
		if (!_context->setBuffer(_bufferName, buffer)) {
			if (error) {
				*error = QStringLiteral("Контекст запрещает создать буфер: %1")
					.arg(_bufferName);
			}
			return false;
		}
	}

	if (!buffer->requestWriteAccess(this)) {
		if (error) {
			*error = QStringLiteral("Буфер занят другим писателем: %1")
				.arg(_bufferName);
		}
		return false;
	}
	const bool saved = buffer->setText(QString::fromUtf8(data));
	buffer->releaseWriteAccess(this);
	if (!saved) {
		qWarning() << "BoardBufferStorage: cannot write buffer" << _bufferName;
		if (error) {
			*error = QStringLiteral("Не удалось записать буфер: %1").arg(_bufferName);
		}
	}
	return saved;
}

std::optional<QByteArray> BoardBufferStorage::load(QString* error) {
	if (error) {
		error->clear();
	}
	if (!_context || _bufferName.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не задан буфер доски");
		}
		return std::nullopt;
	}

	const auto buffer = _context->buffer(_bufferName);
	if (!buffer) {
		if (error) {
			*error = QStringLiteral("Буфер не найден: %1").arg(_bufferName);
		}
		return std::nullopt;
	}
	return buffer->text().toUtf8();
}
