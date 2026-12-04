#include "Content/DirectoryExplorerModule/documents/dual_explorer_document_metadata.h"

QList<DocumentVariable> DualExplorerDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("location"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		// `path` — второе имя `location`: документ находится по обоим именам.
		{ QStringLiteral("path"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("location.left"),
			{ QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("location.right"),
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

QStringList DualExplorerDocumentMetadata::restoreVariables() const {
	return {
		QStringLiteral("location"),
		QStringLiteral("path"),
		QStringLiteral("location.left"),
		QStringLiteral("location.right"),
		QStringLiteral("panel.active"),
		QStringLiteral("columns"),
		QStringLiteral("panel.alias"),
		QStringLiteral("panel.aliases"),
		QStringLiteral("history.depth"),
	};
}
