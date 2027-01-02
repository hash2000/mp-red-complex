#pragma once
#include "Libs/EngineAbstractions/scripting/parser/i_parser.h"

class ParserIdentifiersSpace: public IParser {
public:
	~ParserIdentifiersSpace() override;
	QString name() const override;
	IAstPtr parse(SourceCursor& cursor, std::optional<ParseError>& error) override;
};
