#pragma once
#include "Libs/Board/storage/board_storage.h"

#include <QString>

#include <memory>

class CommandContext;

/// Сохранение доски в именованный буфер контекста.
///
/// Буфер создаётся при первой записи и хранит JSON доски. Права доступа —
/// общие правила ContextBuffer: пока буфер занят другим писателем, сохранить
/// нельзя.
class BoardBufferStorage final : public IBoardStorage {
public:
	BoardBufferStorage(std::shared_ptr<CommandContext> context, QString bufferName);

	QString kind() const override;
	QString location() const override;
	bool save(const QByteArray& data, QString* error = nullptr) override;
	std::optional<QByteArray> load(QString* error = nullptr) override;

private:
	std::shared_ptr<CommandContext> _context;
	QString _bufferName;
};
