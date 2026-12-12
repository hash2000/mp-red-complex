#pragma once
#include <QByteArray>
#include <QString>

#include <optional>

/// Абстрактное сохранение/восстановление доски.
///
/// Документ не знает, где лежит состояние: в отдельной базе данных, в буфере
/// контекста или в другом хранилище. Реализация получает и возвращает уже
/// сериализованный JSON (Board::toJson()/fromJson()).
class IBoardStorage {
public:
	virtual ~IBoardStorage() = default;

	/// Тип хранилища: "database" или "buffer".
	virtual QString kind() const = 0;
	/// Человекочитаемое расположение: путь к файлу базы или имя буфера.
	virtual QString location() const = 0;

	/// Сохранить состояние. false — ошибка, текст в error.
	virtual bool save(const QByteArray& data, QString* error = nullptr) = 0;
	/// Загрузить состояние. nullopt — хранилище недоступно; пустой QByteArray —
	/// хранилище существует, но состояния ещё нет (новая пустая доска).
	virtual std::optional<QByteArray> load(QString* error = nullptr) = 0;
};
