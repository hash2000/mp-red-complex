#pragma once

#include <QtTest/QtTest>

class TestDiag : public QObject {
	Q_OBJECT

private slots:
	// log_redactor
	void testRedactor_HidesWindowsUserPath();
	void testRedactor_HidesHomePath();
	void testRedactor_HidesEmail();
	void testRedactor_HidesSecrets();
	void testRedactor_KeepsOrdinaryText();
	void testRedactor_TruncatesLongText();

	// log_ring_buffer_sink
	void testRingBuffer_KeepsLastRecords();
	void testRingBuffer_WriteFromManyThreads();

	// breadcrumbs
	void testBreadcrumbs_KeepsLastItems();
	void testBreadcrumbs_SerializesToJson();

	// log_rotating_file_sink
	void testFileSink_WritesJsonLines();
	void testFileSink_RotatesAndKeepsFileLimit();

	// log_service
	void testLogService_CapturesQtMessages();
	void testLogService_FiltersByLevel();
	void testLogService_RedactsMessages();
	void testLogService_RejectsSecondInstance();
	void testLogService_RestoresPreviousHandler();
	void testLogService_FlushesEarlyRecordsToFile();

	// bundle
	void testZip_WritesReadableArchive();
	void testBundle_ContainsManifestLogsAndBreadcrumbs();

	// metrics
	void testMetrics_CounterGaugeAndProviders();
	void testMetrics_EncoderBuildsOtlpJson();
	void testMetrics_LogServiceCountsRecords();
	void testMetrics_ExporterPostsSnapshot();

	// crash
	void testCrash_WritesMinidumpForCurrentProcess();
	void testCrash_ReportsAreScannedAndPruned();
	void testCrash_DetectsPreviousSession();
	void testCrash_HangWatchdogWritesReport();
	void testCrash_HelperProcessCrashProducesDump();
	void testCrash_FastFailProducesReport();
	void testCrash_StackOverflowProducesReport();
	void testCrash_BreadcrumbsJournalSurvivesRestart();
	void testWer_ImportsDumpsOnceAndSkipsHandledCrashes();
	void testUploader_UploadsReportToServer();
};
