#pragma once
#include "Content/TextEditorModule/services/text_cache_service.h"

#include <QWidget>

class QTableWidget;

/// Таблица ранее открытых файлов. Не работает с базой: принимает готовый
/// список и отдаёт отредактированный, чтобы документ сам решал, когда
/// сохранять изменения.
class RecentFilesWidget final : public QWidget {
	Q_OBJECT
public:
	explicit RecentFilesWidget(QWidget* parent = nullptr);

	void setFiles(const QList<TextRecentFile>& files);
	QList<TextRecentFile> files() const;

signals:
	void changed();
	void openRequested(const QString& path);
	void saveRequested();
	void reloadRequested();

private:
	void addEmptyRow();

	QTableWidget* table = nullptr;
};
