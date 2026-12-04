#include "Content/DatabaseModule/documents/database_backup_document_metadata.h"

QList<DocumentVariable> DatabaseBackupDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("store"), { QString::fromLatin1(DocumentVariableMime::kText) } },
	};
}

QStringList DatabaseBackupDocumentMetadata::restoreVariables() const {
	return { QStringLiteral("store") };
}

