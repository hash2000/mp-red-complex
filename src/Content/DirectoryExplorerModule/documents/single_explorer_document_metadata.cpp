#include "Content/DirectoryExplorerModule/documents/single_explorer_document_metadata.h"

QList<DocumentVariable> SingleExplorerDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("address"),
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

QString SingleExplorerDocumentMetadata::tooltipVariable() const {
	return QStringLiteral("activeAddress");
}
