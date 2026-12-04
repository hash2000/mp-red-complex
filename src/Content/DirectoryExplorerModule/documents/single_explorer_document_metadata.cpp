#include "Content/DirectoryExplorerModule/documents/single_explorer_document_metadata.h"

QList<DocumentVariable> SingleExplorerDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("location"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		// `path` — второе имя `location`: документ находится по обоим именам.
		{ QStringLiteral("path"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("panel.active"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("columns"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("panel.alias"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("panel.aliases"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("history.depth"),
			{ QString::fromLatin1(DocumentVariableMime::kInteger) } },
	};
}

QStringList SingleExplorerDocumentMetadata::restoreVariables() const {
	return {
		QStringLiteral("location"),
		QStringLiteral("path"),
		QStringLiteral("panel.active"),
		QStringLiteral("columns"),
		QStringLiteral("panel.alias"),
		QStringLiteral("panel.aliases"),
		QStringLiteral("history.depth"),
	};
}
