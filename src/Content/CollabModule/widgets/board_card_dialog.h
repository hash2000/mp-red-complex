#pragma once
#include "Libs/Board/board_types.h"

#include <QColor>
#include <QDialog>
#include <QString>

#include <memory>

/// Диалог создания карточки/линии доски по образцу NewDocumentDialog:
/// слева список типов с глифами, справа описание и параметры создания.
class BoardCardDialog final : public QDialog {
	Q_OBJECT

public:
	enum class CardType {
		TextCard,
		HeaderCard,
		Line,
	};

	struct Result {
		CardType type = CardType::TextCard;
		QString text;
		QString title;
		QString caption;
		BoardCaptionPlacement captionPlacement = BoardCaptionPlacement::Below;
		/// Невалидный цвет — фон по умолчанию из темы доски.
		QColor background;
		qreal lineLength = 180.0;
	};

	explicit BoardCardDialog(QWidget* parent = nullptr);
	~BoardCardDialog() override;

	Result result() const;

	static QString glyph(CardType type);
	static QString title(CardType type);

private:
	struct Private;
	std::unique_ptr<Private> d;
};
