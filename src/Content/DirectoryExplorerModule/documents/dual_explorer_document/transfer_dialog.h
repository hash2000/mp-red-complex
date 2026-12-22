#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"

#include <QDialog>
#include <QList>

#include <memory>

/// Диалог параметров копирования и перемещения в другую панель.
///
/// Как в Total Commander, оба пути можно править вручную: «Откуда» — список
/// адресов по одному в строке (относительные разрешаются от каталога
/// исходной панели), «Куда» — адрес каталога назначения. Кнопка «…» выбирает
/// локальный каталог, остальные схемы набираются текстом. Некорректный адрес
/// подсвечивается подсказкой, кнопка подтверждения блокируется: операция
/// не начинается с неполными параметрами.
class TransferDialog : public QDialog {
	Q_OBJECT
public:
	enum class Kind {
		Copy,
		Move,
	};

	/// `base` — каталог исходной панели: от него разрешаются относительные
	/// адреса, введённые вручную.
	TransferDialog(Kind kind, const QList<DirectoryAddress>& sources,
		const DirectoryAddress& target, const DirectoryAddress& base,
		QWidget* parent = nullptr);
	~TransferDialog() override;

	/// Адреса из поля «Откуда» в порядке строк.
	QList<DirectoryAddress> sources() const;
	/// Каталог назначения из поля «Куда».
	DirectoryAddress target() const;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
