#pragma once
#include "Libs/EngineAbstractions/scripting/parser/i_parser.h"

class ParserInclude : public IParser {
public:
	~ParserInclude() override;
	QString name() const override;
	IAstPtr parse(SourceCursor& cursor, std::optional<ParseError>& error) override;
	QStringList tokens() const override;
};
