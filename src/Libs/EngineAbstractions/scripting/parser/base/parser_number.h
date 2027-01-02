#pragma once
#include "Libs/EngineAbstractions/scripting/parser/i_parser.h"

class ParserNumber : public IParser {
public:
	~ParserNumber() override;
	QString name() const override;
	IAstPtr parse(SourceCursor& cursor, std::optional<ParseError>& error) override;
};
