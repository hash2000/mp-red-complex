## Примеры использования

# Диалог имени и набора mime-типов
```cpp
#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"

const auto descriptor = PropertyDescriptorDialog::request(parent,
    tr("Добавить свойство"), QString(), QStringList(),
    /*nameEditable*/ true);
if (descriptor) {
    // descriptor->name, descriptor->mimeTypes: первый тип — основной
}
```

# Комбобокс
```cpp
props.append({
		"shader_type", "Тип шейдера", PropertyType::Combo,
		"Vertex", QVariant(), false, {"Vertex", "Fragment", "Combine"},
		"", "Выберите тип компиляции"
	});
```

# Текстовое поле (read-only)
```cpp
props.append({
    "id_guid", "GUID", PropertyType::Text,
    node->guid(), QVariant(), true, QStringList(),
    "", "Идентификатор (нельзя изменить)"
	});
```

# Булево значение
```cpp
props.append({
		"is_enabled", "Включено", PropertyType::Boolean,
		node->isEnabled(), QVariant(), false
	});
```

# Число
```cpp
props.append({
		"opacity", "Прозрачность", PropertyType::Number,
		node->opacity(), QVariant(), false, QStringList(),
		"", 0.0, 1.0, 0.05
	});
```

# Путь к файлу
```cpp
props.append({
		"path", "Путь к файлу", PropertyType::PathFile,
		node.path(), QVariant(), false, QStringList(),
		"Images (*.png *.jpg *.tga)", ""
	});
```

# Кнопка
```cpp
props.append({
		"edit", "Редактировать", PropertyType::Button,
		QVariant(), QVariant(), false, QStringList(),
		QString(),
		"🖼️ Редактировать шейдер"
	});
```

# Выбор цвета
```cpp
props.append({
		"main_color", "Основной цвет", PropertyType::Color,
		QColor("#3A7BD5"), QVariant(), false
	});
```

# Поле значения с эллипсисом и копированием
Длинный путь или адрес не должен растягивать панель «Свойства» по горизонтали.
Для таких значений используется `ElidedPathField`: текст сокращается по центру,
полный текст показывается в подсказке и копируется кнопкой в буфер обмена.

```cpp
#include "Libs/BaseWidgets/properties/elided_path_field.h"

auto* path = new ElidedPathField(widget);
path->setObjectName(QStringLiteral("PagedDocumentPath"));
path->setHint(tr("Путь к файлу документа"));
path->setText(QDir::toNativeSeparators(d->path));
form->addRow(tr("Файл:"), path);
```

API: `setText()`/`text()` (полный текст), `setPlaceholderText()` (текст пустого
значения, по умолчанию «—»), `setHint()` (пояснение в подсказке),
`setCopyButtonVisible(false)` (поле-подпись без копирования), `label()` и
`copyButton()` (для стилей и тестов), сигнал `textCopied(const QString&)`.

Поле только показывает значение: редактирование выполняет владелец. Для
переиспользования в другой панели достаточно одной строки в `QFormLayout` —
виджет сам имеет `QSizePolicy::Ignored` по горизонтали и не задаёт минимальную
ширину. Заголовок панели свойств использует тот же виджет без кнопки
копирования.
