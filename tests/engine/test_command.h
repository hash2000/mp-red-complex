#pragma once

#include <QtTest/QtTest>

class TestEngine : public QObject {
	Q_OBJECT

private slots:
	// test_command_parsers
	void testParser_SourceCursorReadUntil_ShouldReturnTextBetweenQuotesMarkers();
	void testParser_ParseAttributesCollection_ShouldReturnAttribetes();
	void testParser_ParseInclude_ShouldReturnIncludeAstWithPath();
	void testParser_ParseSingleTextValue_ShouldReturnAstValue();
	void testParser_ParseMultilineTextValue_ShouldReturnAstValue();
	void testParser_ParseVariable_ShouldCheckRValue_data();
	void testParser_ParseVariable_ShouldCheckRValue();
	void testParser_ParseTypedVariable_ShouldReturnVariableDeclarationWithoutValue();
	void testParser_ParseTypedVariableWithValue_ShouldCompareLTypeAndRType();
	void testParser_ParseTypedVariableWithValue_ShouldRequridTypeMustCorrecponded_data();
	void testParser_ParseTypedVariableWithValue_ShouldRequridTypeMustCorrecponded();
	void testParser_ParseRValueTypedVariable_ShouldReturnVariableDeclarationWithValue();
	void testParser_ParseVariableWithBinding_ShouldReturnVariableDeclarationWithBindName();
	void testParser_ParseBoolValue_ShouldReturnTrueFalseValue_data();
	void testParser_ParseBoolValue_ShouldReturnTrueFalseValue();
	void testParser_ParseNumberValue_ShouldReturnPositiveOrNegativeNumber_data();
	void testParser_ParseNumberValue_ShouldReturnPositiveOrNegativeNumber();
	void testParser_ParseNamespace_ShouldReturnNamespacePath();

	// test_command_context
	void testContext_BuildChildContext();
	void testContext_VariablesLazyMode();
	void testContext_VariablesMutableMode();
	void testContext_VariablesReadOnlyMode();
	void testContext_VariablesAtomicMode();
	void testContext_ScopeIsolation();
	void testContext_BootstrapContextBuilder();
	void testContext_ChildContexts();
	void testContext_PruneDeadContexts();
	void testContext_NameSpacesAliveOnly();
	void testContext_EventIsFired();
	void testContext_VariablesBatchSuppressesChangeSignals();
	void testContext_VariablesBatchWithoutChanges();
	void testContext_ChangedVariablesEmptyOutsideBatch();
	void testContext_ChildContextsReturnOnlyAlive();
	void testContext_CleanupRunsInBackground();
	void testContext_BootstrapMigrations();
	void testContext_BootstrapMigrationErrors();
	void testContext_BootstrapStoreFiles();
	void testContext_ReferenceBootstrap();
	void testContext_RemoveVariable();
	void testContext_DocumentRuleDocument();
	void testContext_DocumentsContextIsReadOnly();
	void testContext_SystemOptionsDocument();
	void testContext_InterceptorPriorityOverVariablesMode();
	void testContext_SystemOptionsDescription();
	void testContext_SystemOptionsStoreRoundTrip();
	void testContext_SystemOptionBounds();
	void testContext_SystemOptionsStoreClampsInteger();
	void testContext_SystemOptionsReloadOnProfileSwitch();

	// test_context_buffer
	void testContextBuffer_TextMetrics();
	void testContextBuffer_MimeTypes();
	void testContextBuffer_CursorMovesAndSelection();
	void testContextBuffer_MultiCursorSelection();
	void testContextBuffer_MultiCursorEdit();
	void testContextBuffer_ReplaceRangeAndDelete();
	void testContextBuffer_CloneIsIndependent();
	void testContextBuffer_LoadAndSaveFile();
	void testContext_BuffersLazyMode();
	void testContext_BuffersMutableMode();
	void testContext_BuffersReadOnlyMode();
	void testContext_BuffersAtomicMode();
	void testContext_BuffersCopy();
	void testContext_BuffersMimeTypesAndRemove();
	void testContext_VariableAliases();
	void testContext_BufferAliases();
	void testBackgroundTaskRegistry();
	void testBackgroundTaskRegistryPauseAndCancel();
	void testContext_BuffersEventFired();
	void testContextBuffer_WriteAccessSingleWriter();
	void testContextBuffer_ObserversSeeChanges();

	// test_command_parser_command
	void testParser_ParseCommand_ShouldReturnNameAndParameters();
	void testParser_ParseCommand_ShouldParseQuotedAndBlockValues();
	void testParser_ParseCommand_ShouldRejectLegacyBlockValues();
	void testParser_ParseCommand_ShouldFailWithoutEquals();
	void testParser_ParseCommand_ShouldRequireCommaSeparator();
	void testCommandProcessor_Execute_CreatesMutableCommandContext();
	void testCommandProcessor_Execute_KeepsParentVariables();
	void testCommandProcessor_Execute_SubstitutesContextVariables();
	void testCommandProcessor_Execute_SubstitutesBindingStyleName();
	void testCommandProcessor_Execute_FailsWithoutContextVariable();
	void testCommandProcessor_ExecuteCommand_SubstitutesContextVariables();
	void testCommandProcessor_Execute_CommandContextIsScoped();

	// palette
	void testPalette_ParsePalette_ShouldReturnPaletteOptions();

	// test_profile
	void testProfile_EmptyProfileInitializedFromDefaults();
	void testProfile_SettingsOverrideDefaults();
	void testProfile_PartialSettingsFallback();
	void testProfile_InvalidSettings();
	void testProfile_UserProfileAllowsEncryptedStores();
	void testProfile_SelectsProfileDirectory();
	void testProfile_HidesEncryptedStoresWithoutAccess();
	void testProfile_BootstrapManagerAppliesProfile();
	void testProfile_BootstrapManagerSyncsEncryptedFlag();
	void testProfile_LaunchOverridesHavePriority();
	void testProfile_LaunchOverridesAreNotPersisted();
	void testProfile_LaunchOverrideRejectsMissingApplication();
	void testProfile_LaunchOverrideRejectsMissingTheme();

	// test_launch_options
	void testLaunchOptions_LongAndShortParameters();
	void testLaunchOptions_EqualsAndLegacyForms();
	void testLaunchOptions_ResetActions();
	void testLaunchOptions_HelpAndInvalidArguments();
	void testLaunchOptions_RejectsPathNames();
	void testLaunchOptions_CommandOption();

	// test_configuration_updater
	void testConfigurationUpdater_CheckResetKeepsExtras();
	void testConfigurationUpdater_HardResetArchivesAndRemovesExtras();
	void testConfigurationUpdater_RejectsInvalidDirectories();

	// test_text_cache
	void testTextCache_BufferStateRoundTrip();
	void testTextCache_BufferStateKeepsDirtyPages();
	void testTextCache_BufferStateRejectsCorruption();
	void testTextCache_HistoryStateRoundTrip();
	void testTextCache_DatabaseSpillAndSessions();
	void testTextCache_CommandContextBufferStorage();
	void testTextCache_EditorStateRoundTrip();
	void testTextCache_DocumentAutosaveRestore();
	void testTextCache_CleanDocumentDoesNotRestore();
	void testTextCache_LinkedBlockSavesIntoParent();
	void testTextCache_LinkedBlockInnerOnly();
	void testTextCache_LinkedBlockWaitsForParent();
	void testTextCache_RecentFiles();
};
