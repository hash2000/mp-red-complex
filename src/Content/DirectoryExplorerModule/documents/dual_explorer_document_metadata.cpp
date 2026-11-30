#include "Content/DirectoryExplorerModule/documents/dual_explorer_document_metadata.h"

QList<DocumentVariable> DualExplorerDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("leftAddress"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("rightAddress"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("activePanel"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("activeAddress"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("columns"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("panelAlias"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("panelAliases"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("historyDepth"),
			{ QString::fromLatin1(DocumentVariableMime::kInteger) } },
	};
}

QString DualExplorerDocumentMetadata::tooltipVariable() const {
	return QStringLiteral("activeAddress");
}
