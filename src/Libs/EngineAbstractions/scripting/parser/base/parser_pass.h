#pragma once
#include "Libs/EngineAbstractions/scripting/parser/i_parser.h"

class ParserPass: public IParser {
public:
	~ParserPass() override;
	QString name() const override;
	IAstPtr parse(SourceCursor& cursor, std::optional<ParseError>& error) override;
};
