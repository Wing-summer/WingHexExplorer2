--!optimize 2
--!strict
--!native
-- Copyright (c) 2026 vantoanvh
-- SPDX-License-Identifier: MIT
-- https://github.com/vantoanvh/LuauParser
--[[
	Parses Luau source into an AST with error recovery, comments and optional CST data, following the Luau C++ parser and lexer.
]]

const LuauRecursionLimit = 1000
const LuauTypeLengthLimit = 1000
const LuauParseErrorLimit = 100

const Confusables = require("./Confusables")
const Syntax = require("./Syntax")

const Eof = 0
const Bang = 33
const Hash = 35
const Percent = 37
const Ampersand = 38
const OpenParen = 40
const CloseParen = 41
const Star = 42
const Plus = 43
const Comma = 44
const Minus = 45
const Dot = 46
const Slash = 47
const Colon = 58
const Semicolon = 59
const Less = 60
const Assign = 61
const Greater = 62
const Question = 63
const OpenBracket = 91
const CloseBracket = 93
const Caret = 94
const OpenBrace = 123
const Pipe = 124
const CloseBrace = 125
const Tilde = 126
const Equal = 257
const LessEqual = 258
const GreaterEqual = 259
const NotEqual = 260
const Dot2 = 261
const Dot3 = 262
const SkinnyArrow = 263
const DoubleColon = 264
const FloorDiv = 265
const InterpStringBegin = 266
const InterpStringMid = 267
const InterpStringEnd = 268
const InterpStringSimple = 269
const AddAssign = 270
const SubAssign = 271
const MulAssign = 272
const DivAssign = 273
const FloorDivAssign = 274
const ModAssign = 275
const PowAssign = 276
const ConcatAssign = 277
const RawString = 278
const QuotedString = 279
const Number = 280
const Name = 281
const Comment = 282
const BlockComment = 283
const Attribute = 284
const AttributeOpen = 285
const BrokenString = 286
const BrokenComment = 287
const BrokenUnicode = 288
const BrokenInterpDoubleBrace = 289
const ReservedAnd = 291
const ReservedBreak = 292
const ReservedDo = 293
const ReservedElse = 294
const ReservedElseif = 295
const ReservedEnd = 296
const ReservedFalse = 297
const ReservedFor = 298
const ReservedFunction = 299
const ReservedIf = 300
const ReservedIn = 301
const ReservedLocal = 302
const ReservedNil = 303
const ReservedNot = 304
const ReservedOr = 305
const ReservedRepeat = 306
const ReservedReturn = 307
const ReservedThen = 308
const ReservedTrue = 309
const ReservedUntil = 310
const ReservedWhile = 311
const ReservedLimit = 312

const EmptyArray: { never } = {}

local HotCommentHeader = true

const BraceType = {
	InterpolatedString = 0,
	Normal = 1,
}

const QuoteStyle = {
	QuotedSimple = 0,
	QuotedSingle = 1,
	QuotedRaw = 2,
	Unquoted = 3,
}

const UnaryOp = {
	Not = 0,
	Minus = 1,
	Len = 2,
}

const CstQuotes = {
	QuotedSingle = 0,
	QuotedDouble = 1,
	QuotedRaw = 2,
	QuotedInterp = 3,
}

const ReversedKeywords = {
	[ReservedAnd] = "and",
	[ReservedBreak] = "break",
	[ReservedDo] = "do",
	[ReservedElse] = "else",
	[ReservedElseif] = "elseif",
	[ReservedEnd] = "end",
	[ReservedFalse] = "false",
	[ReservedFor] = "for",
	[ReservedFunction] = "function",
	[ReservedIf] = "if",
	[ReservedIn] = "in",
	[ReservedLocal] = "local",
	[ReservedNil] = "nil",
	[ReservedNot] = "not",
	[ReservedOr] = "or",
	[ReservedRepeat] = "repeat",
	[ReservedReturn] = "return",
	[ReservedThen] = "then",
	[ReservedTrue] = "true",
	[ReservedUntil] = "until",
	[ReservedWhile] = "while",
}

const IdentifierCharacters = buffer.create(256)

buffer.writeu8(IdentifierCharacters, 95, 1)

for Byte = 65, 90 do
	buffer.writeu8(IdentifierCharacters, Byte, 1)
end

for Byte = 97, 122 do
	buffer.writeu8(IdentifierCharacters, Byte, 1)
end

for Byte = 48, 57 do
	buffer.writeu8(IdentifierCharacters, Byte, 2)
end

const SimpleTokens = buffer.create(512)

buffer.writeu16(SimpleTokens, OpenParen * 2, OpenParen)
buffer.writeu16(SimpleTokens, CloseParen * 2, CloseParen)
buffer.writeu16(SimpleTokens, CloseBracket * 2, CloseBracket)
buffer.writeu16(SimpleTokens, Semicolon * 2, Semicolon)
buffer.writeu16(SimpleTokens, Comma * 2, Comma)
buffer.writeu16(SimpleTokens, Hash * 2, Hash)
buffer.writeu16(SimpleTokens, Question * 2, Question)
buffer.writeu16(SimpleTokens, Ampersand * 2, Ampersand)
buffer.writeu16(SimpleTokens, Pipe * 2, Pipe)
buffer.writeu16(SimpleTokens, Assign * 2, Equal)
buffer.writeu16(SimpleTokens, Less * 2, LessEqual)
buffer.writeu16(SimpleTokens, Greater * 2, GreaterEqual)
buffer.writeu16(SimpleTokens, Tilde * 2, NotEqual)
buffer.writeu16(SimpleTokens, Plus * 2, AddAssign)
buffer.writeu16(SimpleTokens, Star * 2, MulAssign)
buffer.writeu16(SimpleTokens, Percent * 2, ModAssign)
buffer.writeu16(SimpleTokens, Caret * 2, PowAssign)

const BinaryOp = {
	Add = 0,
	Sub = 1,
	Mul = 2,
	Div = 3,
	FloorDiv = 4,
	Mod = 5,
	Pow = 6,
	Concat = 7,
	CompareNe = 8,
	CompareEq = 9,
	CompareLt = 10,
	CompareLe = 11,
	CompareGt = 12,
	CompareGe = 13,
	And = 14,
	Or = 15,
}

-- from Parser.cpp:binaryPriority
const BinaryPriority = {
	[BinaryOp.Add] = { 6, 6 },
	[BinaryOp.Sub] = { 6, 6 },
	[BinaryOp.Mul] = { 7, 7 },
	[BinaryOp.Div] = { 7, 7 },
	[BinaryOp.FloorDiv] = { 7, 7 },
	[BinaryOp.Mod] = { 7, 7 },
	[BinaryOp.Pow] = { 10, 9 },
	[BinaryOp.Concat] = { 5, 4 },
	[BinaryOp.CompareNe] = { 3, 3 },
	[BinaryOp.CompareEq] = { 3, 3 },
	[BinaryOp.CompareLt] = { 3, 3 },
	[BinaryOp.CompareLe] = { 3, 3 },
	[BinaryOp.CompareGt] = { 3, 3 },
	[BinaryOp.CompareGe] = { 3, 3 },
	[BinaryOp.And] = { 2, 2 },
	[BinaryOp.Or] = { 1, 1 },
}

-- from Parser.cpp:parseCompoundOp
const CompoundLookup = {
	[FloorDivAssign] = BinaryOp.FloorDiv,
	[ConcatAssign] = BinaryOp.Concat,
	[ModAssign] = BinaryOp.Mod,
	[PowAssign] = BinaryOp.Pow,
	[AddAssign] = BinaryOp.Add,
	[SubAssign] = BinaryOp.Sub,
	[MulAssign] = BinaryOp.Mul,
	[DivAssign] = BinaryOp.Div,
}

-- from Parser.cpp:parseBinaryOp
const BinaryOpLookup = {
	[Plus] = BinaryOp.Add,
	[Minus] = BinaryOp.Sub,
	[Star] = BinaryOp.Mul,
	[Slash] = BinaryOp.Div,

	[FloorDiv] = BinaryOp.FloorDiv,

	[Percent] = BinaryOp.Mod,
	[Caret] = BinaryOp.Pow,

	[Dot2] = BinaryOp.Concat,
	[NotEqual] = BinaryOp.CompareNe,
	[Equal] = BinaryOp.CompareEq,

	[Less] = BinaryOp.CompareLt,

	[LessEqual] = BinaryOp.CompareLe,

	[Greater] = BinaryOp.CompareGt,

	[GreaterEqual] = BinaryOp.CompareGe,
	[ReservedAnd] = BinaryOp.And,
	[ReservedOr] = BinaryOp.Or,
}

-- from Parser.cpp:parseUnaryOp
const UnaryOpLookup = {
	[ReservedNot] = 0,
	[Minus] = 1,
	[Hash] = 2,
}

-- from Parser.cpp:blockFollow
const BlockFollow = {
	[ReservedElseif] = true,
	[ReservedUntil] = true,
	[ReservedElse] = true,
	[ReservedEnd] = true,
	[Eof] = true,
}

-- from Ast.cpp:isConstantLiteral
const ConstantLiteral = {
	ExprConstantNil = true,
	ExprConstantBool = true,
	ExprConstantNumber = true,
	ExprConstantString = true,
}

-- from Parser.cpp:isExprLValue
const ExprLValues = {
	ExprLocal = true,
	ExprGlobal = true,
	ExprIndexExpr = true,
	ExprIndexName = true,
}

const AllowedClassMetamethods = {
	__init = true,
	__call = true,
	__concat = true,
	__unm = true,
	__add = true,
	__sub = true,
	__mul = true,
	__div = true,
	__mod = true,
	__pow = true,
	__tostring = true,
	__eq = true,
	__lt = true,
	__le = true,
	__iter = true,
	__len = true,
	__idiv = true,
}

const DisallowedClassMetamethods = {
	__index = true,
	__newindex = true,
	__mode = true,
	__metatable = true,
	__type = true,
}

-- from Parser.cpp:kMaxClassPrivateProperties
const kMaxClassPrivateProperties = 255

const HexDigits: { [number]: boolean } = {}
const HexVal: { [number]: number } = {}
const Digits: { [number]: boolean } = {}
const Alpha: { [number]: boolean } = {}

const Spaces = {
	[09] = true,
	[10] = true,
	[11] = true,
	[12] = true,
	[13] = true,
	[32] = true,
}

const Escapes = {
	[97] = 7,
	[98] = 8,
	[102] = 12,
	[110] = 10,
	[114] = 13,
	[116] = 9,
	[118] = 11,
}

for Code = 48, 57 do
	HexDigits[Code] = true
	Digits[Code] = true
	HexVal[Code] = Code - 48
end

for Code = 65, 90 do
	if Code <= 70 then
		HexDigits[Code] = true
		HexVal[Code] = Code - 55
	end

	Alpha[Code] = true
end

for Code = 97, 122 do
	if Code <= 102 then
		HexDigits[Code] = true
		HexVal[Code] = Code - 87
	end

	Alpha[Code] = true
end

type TableIndexerResult = {
	node: Syntax.AstTableIndexer,
	indexerOpenPosition: Syntax.Position,
	indexerClosePosition: Syntax.Position,
	colonPosition: Syntax.Position?,
}

type ParserMethods = {
	parse: (string, Syntax.Options?) -> (boolean, Syntax.Result),
	BraceType: typeof(BraceType),
	QuoteStyle: typeof(QuoteStyle),
	UnaryOp: typeof(UnaryOp),
	BinaryOp: typeof(BinaryOp),
	CstQuotes: typeof(CstQuotes),
	parse_stat: () -> Syntax.AstStat,
	parse_if: () -> Syntax.AstStatIf,
	parse_if_else_expr: () -> Syntax.AstExprIfElse,
	parse_return_type: () -> Syntax.AstTypePack,
	parse_simple_type: (boolean, boolean) -> (Syntax.AstType?, Syntax.AstTypePack?),
	parse_expr: (number?) -> Syntax.AstExpr,
}

type NumberParseResult = "Ok" | "Imprecise" | "HexOverflow" | "BinOverflow" | "Malformed"

-- from Lexer.cpp:fixupQuotedString
const function fixup_quoted_string(data: string): (boolean, string?)
	if #data == 0 or not string.find(data, "\\") then
		return true, data
	end

	const size = #data
	const src = buffer.fromstring(data)
	const buf = buffer.create(size)
	local write = 0
	local i = 0

	while i < size do
		const ch = buffer.readu8(src, i)

		if ch ~= 92 then
			buffer.writeu8(buf, write, ch)
			write += 1
			i += 1

			continue
		end

		if i + 1 == size then
			return false, nil
		end

		const escape = buffer.readu8(src, i + 1)

		i += 2

		if escape == 10 then
			buffer.writeu8(buf, write, 10)
			write += 1
		elseif escape == 13 then
			buffer.writeu8(buf, write, 10)
			write += 1

			if i < size and buffer.readu8(src, i) == 10 then
				i += 1
			end
		elseif escape == 0 then
			return false, nil
		elseif escape == 120 then
			if i + 2 > size then
				return false, nil
			end

			local code = 0

			for j = 0, 1 do
				const c = buffer.readu8(src, i + j)

				if not HexDigits[c] then
					return false, nil
				end

				const hexVal = if Digits[c] then c - 48 else bit32.bor(c, 32) - 97 + 10

				code = 16 * code + hexVal
			end

			buffer.writeu8(buf, write, code)
			write += 1
			i += 2
		elseif escape == 122 then
			while i < size and Spaces[buffer.readu8(src, i)] do
				i += 1
			end
		elseif escape == 117 then
			if i + 3 > size then
				return false, nil
			end

			if buffer.readu8(src, i) ~= 123 then
				return false, nil
			end

			i += 1

			if buffer.readu8(src, i) == 125 then
				return false, nil
			end

			local code = 0
			local ended = false

			for j = 0, 15 do
				if i == size then
					return false, nil
				end

				const c = buffer.readu8(src, i)

				if c == 125 then
					ended = true

					break
				end

				if not HexDigits[c] then
					return false, nil
				end

				const hexVal = if Digits[c] then c - 48 else bit32.bor(c, 32) - 97 + 10

				code = 16 * code + hexVal
				i += 1
			end

			if not ended then
				if i == size or buffer.readu8(src, i) ~= 125 then
					return false, nil
				end
			end

			i += 1

			if code < 0x80 then
				buffer.writeu8(buf, write, code)
				write += 1
			elseif code < 0x800 then
				buffer.writeu8(buf, write, bit32.bor(0xC0, bit32.rshift(code, 6)))
				buffer.writeu8(buf, write + 1, bit32.bor(0x80, bit32.band(code, 0x3F)))
				write += 2
			elseif code < 0x10000 then
				buffer.writeu8(buf, write, bit32.bor(0xE0, bit32.rshift(code, 12)))
				buffer.writeu8(buf, write + 1, bit32.bor(0x80, bit32.band(bit32.rshift(code, 6), 0x3F)))
				buffer.writeu8(buf, write + 2, bit32.bor(0x80, bit32.band(code, 0x3F)))
				write += 3
			elseif code < 0x110000 then
				buffer.writeu8(buf, write, bit32.bor(0xF0, bit32.rshift(code, 18)))
				buffer.writeu8(buf, write + 1, bit32.bor(0x80, bit32.band(bit32.rshift(code, 12), 0x3F)))
				buffer.writeu8(buf, write + 2, bit32.bor(0x80, bit32.band(bit32.rshift(code, 6), 0x3F)))
				buffer.writeu8(buf, write + 3, bit32.bor(0x80, bit32.band(code, 0x3F)))
				write += 4
			else
				return false, nil
			end
		else
			if Digits[escape] then
				local code = escape - 48

				for j = 0, 1 do
					if i == size then
						break
					end

					const c = buffer.readu8(src, i)

					if not Digits[c] then
						break
					end

					code = 10 * code + (c - 48)
					i += 1
				end

				if code > 255 then
					return false, nil
				end

				buffer.writeu8(buf, write, code)
				write += 1
			else
				buffer.writeu8(buf, write, Escapes[escape] or escape)
				write += 1
			end
		end
	end

	return true, buffer.readstring(buf, 0, write)
end

-- from Lexer.cpp:fixupMultilineString
const function fixup_multiline_string(data: string): string
	if #data == 0 then
		return data
	end

	data = string.gsub(data, "^\r?\n", "")
	data = string.gsub(data, "\r\n", "\n")

	return data
end

-- from Lexer.cpp:Lexeme::toString
const function lexeme_to_string(t: number, data: string?, codepoint: number?): string
	if t == Eof then
		return "<eof>"
	elseif t == Equal then
		return "'=='"
	elseif t == LessEqual then
		return "'<='"
	elseif t == GreaterEqual then
		return "'>='"
	elseif t == NotEqual then
		return "'~='"
	elseif t == Dot2 then
		return "'..'"
	elseif t == Dot3 then
		return "'...'"
	elseif t == SkinnyArrow then
		return "'->'"
	elseif t == DoubleColon then
		return "'::'"
	elseif t == FloorDiv then
		return "'//'"
	elseif t == AddAssign then
		return "'+='"
	elseif t == SubAssign then
		return "'-='"
	elseif t == MulAssign then
		return "'*='"
	elseif t == DivAssign then
		return "'/='"
	elseif t == FloorDivAssign then
		return "'//='"
	elseif t == ModAssign then
		return "'%='"
	elseif t == PowAssign then
		return "'^='"
	elseif t == ConcatAssign then
		return "'..='"
	elseif t == RawString or t == QuotedString then
		if data then
			return `"{data}"`
		else
			return "string"
		end
	elseif t == InterpStringBegin then
		if data then
			return `\`{data}\{`
		else
			return "the beginning of an interpolated string"
		end
	elseif t == InterpStringMid then
		if data then
			return `\}{data}\{`
		else
			return "the middle of an interpolated string"
		end
	elseif t == InterpStringEnd then
		if data then
			return `\}{data}\``
		else
			return "the end of an interpolated string"
		end
	elseif t == InterpStringSimple then
		if data then
			return `\`{data}\``
		else
			return "interpolated string"
		end
	elseif t == Number then
		if data then
			return `'{data}'`
		else
			return "number"
		end
	elseif t == Name then
		if data then
			return `'{data}'`
		else
			return "identifier"
		end
	elseif t == Comment then
		return "comment"
	elseif t == Attribute then
		if data then
			return `'{data}'`
		else
			return "attribute"
		end
	elseif t == AttributeOpen then
		return "'@['"
	elseif t == BrokenString then
		return "malformed string"
	elseif t == BrokenComment then
		return "unfinished comment"
	elseif t == BrokenInterpDoubleBrace then
		return "'{{', which is invalid (did you mean '\\{'?)"
	elseif t == BrokenUnicode then
		if codepoint then
			const confusable = Confusables[codepoint]
			if confusable then
				return `Unicode character {string.format("U+%x", codepoint)} (did you mean '{confusable}'?)`
			end

			return string.format("Unicode character U+%x", codepoint)
		else
			return "invalid UTF-8 sequence"
		end
	else
		if t < 256 then
			return string.format("'%c'", t)
		elseif ReversedKeywords[t] then
			return `'{ReversedKeywords[t]}'`
		else
			return "<unknown>"
		end
	end
end

-- from Ast.cpp:isLiteralTable
const function is_literal_table(expr: Syntax.AstExpr): boolean
	if expr.kind ~= "ExprTable" then
		return false
	end

	for _, item in expr.items do
		if item.kind == "General" then
			return false
		elseif item.kind == "Record" or item.kind == "List" then
			if not ConstantLiteral[item.value.kind] and not is_literal_table(item.value) then
				return false
			end
		end
	end

	return true
end

-- from Parser.cpp:isPrivateFieldName
const function is_private_field_name(name: string): boolean
	return string.byte(name, 1) == 95 and string.byte(name, 2) ~= 95
end

-- from Parser.cpp:getClassFieldNameError
const function get_class_field_name_error(name: string, access: Syntax.AstClassAccess): string?
	if access == "Private" then
		if string.sub(name, 1, 2) == "__" then
			return "Private class properties cannot start with '__'"
		elseif string.byte(name, 1) ~= 95 then
			return "Private class properties must begin with '_'"
		end
	elseif is_private_field_name(name) then
		return "Public class properties cannot begin with '_'"
	end

	return nil
end

-- from Parser.cpp:deprecatedArgsValidator
const function deprecated_args_validator(attrLoc: Syntax.Location, args: { Syntax.AstExpr }): { Syntax.ParseError }
	const errors: { Syntax.ParseError } = {}

	if #args == 0 then
		return errors
	end

	if #args > 1 then
		table.insert(errors, {
			location = attrLoc,
			message = "@deprecated can be parametrized only by 1 argument",
		})

		return errors
	end

	const arg = args[1]

	if arg.kind ~= "ExprTable" then
		table.insert(errors, {
			location = arg.location,
			message = "Unknown argument type for @deprecated",
		})

		return errors
	end

	for _, item in arg.items do
		if item.key and item.kind == "Record" and item.key.kind == "ExprConstantString" then
			const keyString = item.key.value

			if keyString ~= "use" and keyString ~= "reason" then
				table.insert(errors, {
					location = item.key.location,
					message = `Unknown argument '{keyString}' for @deprecated. Only string constants for 'use' and 'reason' are allowed`,
				})
			elseif item.value.kind ~= "ExprConstantString" then
				table.insert(errors, {
					location = item.value.location,
					message = `Only constant string allowed as value for '{keyString}'`,
				})
			end
		else
			table.insert(errors, {
				location = item.value.location,
				message = "Only constants keys 'use' and 'reason' are allowed for @deprecated attribute",
			})
		end
	end

	return errors
end

-- from Parser.cpp:kAttributeEntries
const kAttributeEntries = {
	checked = {type = "Checked"},
	native = {type = "Native"},

	deprecated = {
		type = "Deprecated",
		argsValidator = deprecated_args_validator,
	},
}

-- from Parser.cpp:kDebugAttributeEntries
const kDebugAttributeEntries = {
	noinline = { type = "NoInline" },
}

local Options = {} :: Syntax.Options

local CaptureComments = Options.captureComments
local StoreCstData = Options.storeCstData

local SourceBuffer = buffer.create(0)
local SourceSize = 0

local SourceOffset = 0
local LineNumber = 0
local LineOffset = 0

local BraceStack: { number } = {}
local BraceStackSize = 0

local TokenType = Eof

local TokenStartLine = 0
local TokenStartColumn = 0
local TokenEndLine = 0
local TokenEndColumn = 0

local PreviousStartLine = 0
local PreviousStartColumn = 0
local PreviousEndLine = 0
local PreviousEndColumn = 0

local TokenString: string? = nil
local TokenAux: number? = nil
local TokenCodepoint: number? = nil

local RecursionCounter = 0

local CommentLocations: { Syntax.Comment } = {}
const PendingComments: { Syntax.Comment } = {}
local HotComments = {} :: { Syntax.HotComment }
local ParseErrors: { Syntax.ParseError } = {}
local DeclaredExportBindings: { [string]: Syntax.Location } = {}
local HasModuleReturn = false
local UserDefinedClasses = false
local InClassMethodBody = false

local NextType = Eof
local NextStartLine = 0
local NextEndLine = 0

local NextStartColumn = 0
local NextEndColumn = 0

local NextCodepoint: number? = nil
local NextString: string? = nil
local NextAux: number? = nil

local SuspectType = Eof

local SuspectLine = 0

local MatchRecoveryStopOnToken = table.create(312, 0)

MatchRecoveryStopOnToken[Eof] = 1

local FunctionStack = { { Vararg = true, LoopDepth = 0 } :: Syntax.FunctionState }

local LocalStack: { Syntax.AstLocal? } = {}
local LocalMap: { [string]: Syntax.AstLocal? } = {}

-- from Lexer.cpp:Lexer::readNext
const function read_next(skip_comments: boolean)
	local ptr = SourceOffset
	local cur_line = LineNumber
	local cur_line_offset = LineOffset

	const buff = SourceBuffer
	const sourceSize = SourceSize
	const IdentifierCharactersLookup = IdentifierCharacters
	const SimpleTokensLookup = SimpleTokens

	while true do
		if ptr >= sourceSize then
			SourceOffset = ptr
			LineNumber = cur_line
			LineOffset = cur_line_offset

			NextType = Eof
			NextEndLine = cur_line
			NextEndColumn = ptr - cur_line_offset

			NextStartLine = cur_line
			NextStartColumn = ptr - cur_line_offset

			return
		end

		const c = buffer.readu8(buff, ptr)

		if c == 32 or c == 9 then
			ptr += 1
		elseif c == 10 then
			cur_line += 1
			ptr += 1
			cur_line_offset = ptr
		elseif c == 13 then
			if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
				ptr += 2
				cur_line += 1
				cur_line_offset = ptr
			else
				ptr += 1
			end
		elseif c == 11 or c == 12 then
			ptr += 1
		else
			break
		end
	end

	NextStartLine = cur_line
	NextStartColumn = ptr - cur_line_offset
	NextString = nil
	NextAux = nil
	NextCodepoint = nil

	const ch = buffer.readu8(buff, ptr)
	const characterType = buffer.readu8(IdentifierCharactersLookup, ch)
	const start_ptr = ptr

	ptr += 1

	if characterType == 1 then
		while ptr < sourceSize do
			const c = buffer.readu8(buff, ptr)

			if buffer.readu8(IdentifierCharactersLookup, c) ~= 0 then
				ptr += 1
			else
				break
			end
		end

		const identifierLength = ptr - start_ptr
		local identifierType = Name

		if identifierLength == 2 then
			const bytes = buffer.readu16(buff, start_ptr)

			if bytes == 0x6f64 then
				identifierType = ReservedDo
			elseif bytes == 0x6669 then
				identifierType = ReservedIf
			elseif bytes == 0x6e69 then
				identifierType = ReservedIn
			elseif bytes == 0x726f then
				identifierType = ReservedOr
			end
		elseif identifierLength == 3 then
			const firstBytes = buffer.readu16(buff, start_ptr)
			const thirdByte = buffer.readu8(buff, start_ptr + 2)

			if firstBytes == 0x6e61 and thirdByte == 100 then
				identifierType = ReservedAnd
			elseif firstBytes == 0x6e65 and thirdByte == 100 then
				identifierType = ReservedEnd
			elseif firstBytes == 0x6f66 and thirdByte == 114 then
				identifierType = ReservedFor
			elseif firstBytes == 0x696e and thirdByte == 108 then
				identifierType = ReservedNil
			elseif firstBytes == 0x6f6e and thirdByte == 116 then
				identifierType = ReservedNot
			end
		elseif identifierLength == 4 then
			const bytes = buffer.readu32(buff, start_ptr)

			if bytes == 0x65736c65 then
				identifierType = ReservedElse
			elseif bytes == 0x6e656874 then
				identifierType = ReservedThen
			elseif bytes == 0x65757274 then
				identifierType = ReservedTrue
			end
		elseif identifierLength == 5 then
			const firstBytes = buffer.readu32(buff, start_ptr)
			const fifthByte = buffer.readu8(buff, start_ptr + 4)

			if firstBytes == 0x61657262 and fifthByte == 107 then
				identifierType = ReservedBreak
			elseif firstBytes == 0x736c6166 and fifthByte == 101 then
				identifierType = ReservedFalse
			elseif firstBytes == 0x61636f6c and fifthByte == 108 then
				identifierType = ReservedLocal
			elseif firstBytes == 0x69746e75 and fifthByte == 108 then
				identifierType = ReservedUntil
			elseif firstBytes == 0x6c696877 and fifthByte == 101 then
				identifierType = ReservedWhile
			end
		elseif identifierLength == 6 then
			const firstBytes = buffer.readu32(buff, start_ptr)
			const lastBytes = buffer.readu16(buff, start_ptr + 4)

			if firstBytes == 0x65736c65 and lastBytes == 0x6669 then
				identifierType = ReservedElseif
			elseif firstBytes == 0x65706572 and lastBytes == 0x7461 then
				identifierType = ReservedRepeat
			elseif firstBytes == 0x75746572 and lastBytes == 0x6e72 then
				identifierType = ReservedReturn
			end
		elseif
			identifierLength == 8
			and buffer.readu32(buff, start_ptr) == 0x636e7566
			and buffer.readu32(buff, start_ptr + 4) == 0x6e6f6974
		then
			identifierType = ReservedFunction
		end

		NextType = identifierType

		if identifierType == Name then
			NextString = buffer.readstring(buff, start_ptr, ptr - start_ptr)
		end
	elseif characterType == 2 then
		while ptr < sourceSize do
			const numberChar = buffer.readu8(buff, ptr)
			const numberCharacterType = buffer.readu8(IdentifierCharactersLookup, numberChar)

			if numberCharacterType == 2 or numberChar == 46 or numberChar == 95 then
				ptr += 1
			elseif numberChar == 101 or numberChar == 69 then
				ptr += 1

				if ptr < sourceSize then
					const exp_ch = buffer.readu8(buff, ptr)

					if exp_ch == 43 or exp_ch == 45 then
						ptr += 1
					end
				end
			else
				break
			end
		end

		while ptr < sourceSize do
			const suffixChar = buffer.readu8(buff, ptr)

			if buffer.readu8(IdentifierCharactersLookup, suffixChar) ~= 0 then
				ptr += 1
			else
				break
			end
		end

		NextType = Number
		NextString = buffer.readstring(buff, start_ptr, ptr - start_ptr)
	elseif ch == 34 or ch == 39 then
		const delim = ch
		const content_start = ptr

		while ptr < sourceSize do
			const c = buffer.readu8(buff, ptr)

			if c == delim then
				break
			elseif c == 92 then
				ptr += 1

				if ptr < sourceSize then
					const esc = buffer.readu8(buff, ptr)

					if esc == 0 then
						continue
					elseif esc == 10 then
						cur_line += 1
						cur_line_offset = ptr + 1
					elseif esc == 13 then
						if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
							cur_line += 1
							ptr += 1
							cur_line_offset = ptr + 1
						end
					elseif esc == 122 then
						ptr += 1

						while ptr < sourceSize do
							const wc = buffer.readu8(buff, ptr)

							if wc == 32 or wc == 9 or wc == 10 or wc == 13 or wc == 11 or wc == 12 then
								if wc == 10 then
									cur_line += 1
									cur_line_offset = ptr + 1
								elseif wc == 13 then
									if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
										ptr += 1
										cur_line += 1
										cur_line_offset = ptr + 1
									end
								end

								ptr += 1
							else
								ptr -= 1

								break
							end
						end
					end
				end
			elseif c == 0 or c == 10 or c == 13 then
				NextType = BrokenString

				break
			end

			ptr += 1
		end

		if NextType == BrokenString then
		elseif ptr >= sourceSize then
			NextType = BrokenString
		else
			NextType = QuotedString
			NextString = buffer.readstring(buff, content_start, ptr - content_start)
			NextAux = if delim == 39 then 0 else 1
			ptr += 1
		end
	elseif buffer.readu16(SimpleTokensLookup, ch * 2) ~= 0 then
		const directToken = buffer.readu16(SimpleTokensLookup, ch * 2)

		if directToken > 255 and ptr < sourceSize and buffer.readu8(buff, ptr) == 61 then
			ptr += 1
			NextType = directToken
		else
			NextType = ch
		end
	elseif ch == 45 then
		const next_ch = if ptr < sourceSize then buffer.readu8(buff, ptr) else 0

		if next_ch == 62 then
			ptr += 1
			NextType = SkinnyArrow
		elseif next_ch == 61 then
			ptr += 1
			NextType = SubAssign
		elseif next_ch == 45 then
			ptr += 1

			const comment_start = ptr

			local is_block = false

			if ptr < sourceSize and buffer.readu8(buff, ptr) == 91 then
				const sep_start = ptr

				ptr += 1

				local count = 0

				while ptr < sourceSize and buffer.readu8(buff, ptr) == 61 do
					ptr += 1
					count += 1
				end

				if ptr < sourceSize and buffer.readu8(buff, ptr) == 91 then
					is_block = true
					ptr += 1

					local found_end = false

					while ptr < sourceSize do
						const c = buffer.readu8(buff, ptr)

						if c == 93 then
							local c2_idx = ptr + 1
							local close_count = 0

							while c2_idx < sourceSize and buffer.readu8(buff, c2_idx) == 61 do
								c2_idx += 1
								close_count += 1
							end

							if close_count == count and c2_idx < sourceSize and buffer.readu8(buff, c2_idx) == 93 then
								ptr = c2_idx + 1
								found_end = true

								break
							end
						elseif c == 10 then
							cur_line += 1
							cur_line_offset = ptr + 1
						end

						ptr += 1
					end

					if not found_end then
						NextType = BrokenComment
					else
						NextType = BlockComment
					end
				else
					ptr = sep_start
				end
			end

			if not is_block then
				while ptr < sourceSize do
					const c = buffer.readu8(buff, ptr)

					if c == 10 or c == 13 then
						break
					end

					ptr += 1
				end

				NextType = Comment
			end

			if
				not skip_comments
				or (
					NextType == Comment
					and comment_start < ptr
					and buffer.readu8(buff, comment_start) == 33
				)
			then
				NextString = buffer.readstring(buff, comment_start, ptr - comment_start)
			end
		else
			NextType = Minus
		end
	elseif ch == 46 then
		const next_ch = if ptr < sourceSize then buffer.readu8(buff, ptr) else 0

		if next_ch == 46 then
			ptr += 1

			const third_ch = if ptr < sourceSize then buffer.readu8(buff, ptr) else 0

			if third_ch == 46 then
				ptr += 1
				NextType = Dot3
			elseif third_ch == 61 then
				ptr += 1
				NextType = ConcatAssign
			else
				NextType = Dot2
			end
		else
			if buffer.readu8(IdentifierCharactersLookup, next_ch) == 2 then
				ptr -= 1

				const n_start = ptr

				while ptr < sourceSize do
					const numberChar = buffer.readu8(buff, ptr)
					const numberCharacterType = buffer.readu8(IdentifierCharactersLookup, numberChar)

					if numberCharacterType == 2 or numberChar == 46 or numberChar == 95 then
						ptr += 1
					elseif numberChar == 101 or numberChar == 69 then
						ptr += 1

						if ptr < sourceSize then
							const exp_ch = buffer.readu8(buff, ptr)

							if exp_ch == 43 or exp_ch == 45 then
								ptr += 1
							end
						end
					else
						break
					end
				end

				while ptr < sourceSize do
					const suffixChar = buffer.readu8(buff, ptr)

					if buffer.readu8(IdentifierCharactersLookup, suffixChar) ~= 0 then
						ptr += 1
					else
						break
					end
				end

				NextType = Number
				NextString = buffer.readstring(buff, n_start, ptr - n_start)
			else
				NextType = Dot
			end
		end
	elseif ch == 47 then
		const next_ch = if ptr < sourceSize then buffer.readu8(buff, ptr) else 0

		if next_ch == 61 then
			ptr += 1
			NextType = DivAssign
		elseif next_ch == 47 then
			ptr += 1

			if ptr < sourceSize and buffer.readu8(buff, ptr) == 61 then
				ptr += 1
				NextType = FloorDivAssign
			else
				NextType = FloorDiv
			end
		else
			NextType = Slash
		end
	elseif ch == 58 then
		if ptr < sourceSize and buffer.readu8(buff, ptr) == 58 then
			ptr += 1
			NextType = DoubleColon
		else
			NextType = Colon
		end
	elseif
		ch == 123
		or ch == 125
	then
		if ch == 123 then
			if BraceStackSize > 0 then
				BraceStackSize += 1
				BraceStack[BraceStackSize] = BraceType.Normal
			end

			NextType = ch
		elseif ch == 125 then
			if BraceStackSize == 0 then
				NextType = ch
			else
				const top = BraceStack[BraceStackSize]

				BraceStack[BraceStackSize] = nil
				BraceStackSize -= 1

				if top ~= BraceType.InterpolatedString then
					NextType = ch
				else
					const sectionStart = ptr
					local sectionDone = false

					while ptr < sourceSize do
						const c = buffer.readu8(buff, ptr)

						if c == 96 then
							NextType = InterpStringEnd
							NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
							ptr += 1
							sectionDone = true

							break
						elseif c == 0 or c == 13 or c == 10 then
							NextType = BrokenString
							sectionDone = true

							break
						elseif c == 92 then
							if
								ptr + 2 < sourceSize
								and buffer.readu8(buff, ptr + 1) == 117
								and buffer.readu8(buff, ptr + 2) == 123
							then
								ptr += 3
							else
								ptr += 1

								if ptr < sourceSize then
									const esc = buffer.readu8(buff, ptr)

									if esc == 0 then
										continue
									elseif esc == 13 then
										if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
											cur_line += 1
											ptr += 1
											cur_line_offset = ptr + 1
										end

										ptr += 1
									elseif esc == 122 then
										ptr += 1

										while ptr < sourceSize do
											const wc = buffer.readu8(buff, ptr)

											if
												wc ~= 32
												and wc ~= 9
												and wc ~= 13
												and wc ~= 10
												and wc ~= 11
												and wc ~= 12
											then
												break
											end

											if wc == 10 then
												cur_line += 1
												cur_line_offset = ptr + 1
											elseif
												wc == 13
												and ptr + 1 < sourceSize
												and buffer.readu8(buff, ptr + 1) == 10
											then
												ptr += 1
												cur_line += 1
												cur_line_offset = ptr + 1
											end

											ptr += 1
										end
									elseif esc == 10 then
										cur_line += 1
										cur_line_offset = ptr + 1
										ptr += 1
									else
										ptr += 1
									end
								end
							end
						elseif c == 123 then
							BraceStackSize += 1
							BraceStack[BraceStackSize] = BraceType.InterpolatedString

							if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 123 then
								NextType = BrokenInterpDoubleBrace
								NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
								ptr += 2
								sectionDone = true

								break
							end

							NextType = InterpStringMid
							NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
							ptr += 1
							sectionDone = true

							break
						else
							ptr += 1
						end
					end

					if not sectionDone then
						NextType = BrokenString
					end
				end
			end
		else
			NextType = ch
		end
	elseif ch == 96 then
		const sectionStart = ptr
		local sectionDone = false

		while ptr < sourceSize do
			const c = buffer.readu8(buff, ptr)

			if c == 96 then
				NextType = InterpStringSimple
				NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
				ptr += 1
				sectionDone = true

				break
			elseif c == 0 or c == 13 or c == 10 then
				NextType = BrokenString
				sectionDone = true

				break
			elseif c == 92 then
				if ptr + 2 < sourceSize and buffer.readu8(buff, ptr + 1) == 117 and buffer.readu8(buff, ptr + 2) == 123 then
					ptr += 3
				else
					ptr += 1

					if ptr < sourceSize then
						const esc = buffer.readu8(buff, ptr)

						if esc == 0 then
							continue
						elseif esc == 13 then
							if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
								cur_line += 1
								ptr += 1
								cur_line_offset = ptr + 1
							end

							ptr += 1
						elseif esc == 122 then
							ptr += 1

							while ptr < sourceSize do
								const wc = buffer.readu8(buff, ptr)

								if wc ~= 32 and wc ~= 9 and wc ~= 13 and wc ~= 10 and wc ~= 11 and wc ~= 12 then
									break
								end

								if wc == 10 then
									cur_line += 1
									cur_line_offset = ptr + 1
								elseif wc == 13 and ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 10 then
									ptr += 1
									cur_line += 1
									cur_line_offset = ptr + 1
								end

								ptr += 1
							end
						elseif esc == 10 then
							cur_line += 1
							cur_line_offset = ptr + 1
							ptr += 1
						else
							ptr += 1
						end
					end
				end
			elseif c == 123 then
				BraceStackSize += 1
				BraceStack[BraceStackSize] = BraceType.InterpolatedString

				if ptr + 1 < sourceSize and buffer.readu8(buff, ptr + 1) == 123 then
					NextType = BrokenInterpDoubleBrace
					NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
					ptr += 2
					sectionDone = true

					break
				end

				NextType = InterpStringBegin
				NextString = buffer.readstring(buff, sectionStart, ptr - sectionStart)
				ptr += 1
				sectionDone = true

				break
			else
				ptr += 1
			end
		end

		if not sectionDone then
			NextType = BrokenString
		end
	elseif ch == 91 then
		local count = 0

		while ptr < sourceSize and buffer.readu8(buff, ptr) == 61 do
			ptr += 1
			count += 1
		end

		if ptr < sourceSize and buffer.readu8(buff, ptr) == 91 then
			ptr += 1

			const ls_start = ptr
			local found = false

			while ptr < sourceSize do
				if buffer.readu8(buff, ptr) == 93 then
					local c2 = ptr + 1
					local cc = 0

					while c2 < sourceSize and buffer.readu8(buff, c2) == 61 do
						c2 += 1
						cc += 1
					end

					if cc == count and c2 < sourceSize and buffer.readu8(buff, c2) == 93 then
						NextType = RawString
						NextString = buffer.readstring(buff, ls_start, ptr - ls_start)
						ptr = c2 + 1
						NextAux = count
						found = true

						break
					end
				elseif buffer.readu8(buff, ptr) == 10 then
					cur_line += 1
					cur_line_offset = ptr + 1
				end

				ptr += 1
			end

			if not found then
				NextType = BrokenString
			end
		elseif count == 0 then
			NextType = OpenBracket
		else
			NextType = BrokenString
		end
	elseif ch == 64 then
		if ptr < sourceSize and buffer.readu8(buff, ptr) == 91 then
			ptr += 1
			NextType = AttributeOpen
		else
			NextType = Attribute

			if ptr < sourceSize then
				const first = buffer.readu8(buff, ptr)

				if buffer.readu8(IdentifierCharactersLookup, first) == 1 then
					const name_start = ptr

					ptr += 1

					while ptr < sourceSize do
						const c = buffer.readu8(buff, ptr)

						if buffer.readu8(IdentifierCharactersLookup, c) ~= 0 then
							ptr += 1
						else
							break
						end
					end

					NextString = buffer.readstring(buff, name_start, ptr - name_start)
				else
					NextString = ""
				end
			else
				NextString = ""
			end
		end
	else
		if bit32.btest(ch, 0x80) then
			local cp = 0
			local seq_len = 0

			if bit32.band(ch, 0xE0) == 0xC0 then
				seq_len = 1
				cp = bit32.band(ch, 0x1F)
			elseif bit32.band(ch, 0xF0) == 0xE0 then
				seq_len = 2
				cp = bit32.band(ch, 0x0F)
			elseif bit32.band(ch, 0xF8) == 0xF0 then
				seq_len = 3
				cp = bit32.band(ch, 0x07)
			else
				NextType = BrokenUnicode
				seq_len = -1
			end

			if seq_len ~= -1 then
				local ok = true

				for i = 1, seq_len do
					if ptr >= sourceSize then
						ok = false

						break
					end

					const c = buffer.readu8(buff, ptr)

					if bit32.band(c, 0xC0) ~= 0x80 then
						ok = false

						break
					end

					cp = bit32.lshift(cp, 6) + bit32.band(c, 0x3F)
					ptr += 1
				end

				if ok then
					NextType = BrokenUnicode
					NextCodepoint = cp
				else
					NextType = BrokenUnicode
				end
			end
		else
			NextType = ch
		end
	end

	if ptr > sourceSize then
		ptr = sourceSize
	end

	SourceOffset = ptr
	LineNumber = cur_line
	LineOffset = cur_line_offset
	NextEndLine = cur_line
	NextEndColumn = ptr - cur_line_offset

	if NextType == BrokenInterpDoubleBrace then
		NextEndColumn -= 2
	end
end

-- from Parser.cpp:nextLexeme
const function fill_next()
	while true do
		read_next(not CaptureComments)

		if NextType == Comment or NextType == BlockComment or NextType == BrokenComment then
			if CaptureComments then
				table.insert(PendingComments, {
					type = NextType,
					location = {
						begin = vector.create(NextStartLine, NextStartColumn),
						end_ = vector.create(NextEndLine, NextEndColumn),
					},
				})
			end

			if NextType == Comment and NextString and string.byte(NextString :: string, 1) == 33 then
				if HotComments == EmptyArray then
					HotComments = {}
				end

				const text = NextString :: string
				local ending = #text

				while ending > 0 do
					const byte = string.byte(text, ending)

					if byte and Spaces[byte] then
						ending -= 1
					else
						break
					end
				end

				table.insert(
					HotComments,
					{
						header = HotCommentHeader,
						location = {
							begin = vector.create(NextStartLine, NextStartColumn),
							end_ = vector.create(NextEndLine, NextEndColumn),
						},
						content = string.sub(text, 2, ending),
					} :: Syntax.HotComment
				)
			end

			if NextType == BrokenComment then
				return
			end

			continue
		end

		break
	end
end

-- from Parser.cpp:nextLexeme
const function next_lexeme()
	PreviousStartLine = TokenStartLine
	PreviousStartColumn = TokenStartColumn
	PreviousEndLine = TokenEndLine
	PreviousEndColumn = TokenEndColumn

	TokenType = NextType
	TokenStartLine = NextStartLine
	TokenStartColumn = NextStartColumn
	TokenEndLine = NextEndLine
	TokenEndColumn = NextEndColumn
	TokenString = NextString
	TokenAux = NextAux
	TokenCodepoint = NextCodepoint

	if #PendingComments > 0 then
		if CommentLocations == EmptyArray then
			CommentLocations = {}
		end

		for Index = 1, #PendingComments do
			table.insert(CommentLocations, PendingComments[Index])
		end

		table.clear(PendingComments)
	end

	fill_next()
end

-- from Lexer.h:Lexeme
const function current_location(): Syntax.Location
	return {
		begin = vector.create(TokenStartLine, TokenStartColumn),
		end_ = vector.create(TokenEndLine, TokenEndColumn),
	}
end

-- from Lexer.cpp:Lexer::previousLocation
const function previous_location(): Syntax.Location
	return {
		begin = vector.create(PreviousStartLine, PreviousStartColumn),
		end_ = vector.create(PreviousEndLine, PreviousEndColumn),
	}
end

-- from Location.h:Position::operator==
const function positions_equal(a: Syntax.Position, b: Syntax.Position): boolean
	return a.x == b.x and a.y == b.y
end

-- from Location.h:Location::operator==
const function locations_equal(a: Syntax.Location, b: Syntax.Location): boolean
	return positions_equal(a.begin, b.begin) and positions_equal(a.end_, b.end_)
end

-- from Parser.cpp:ParseError::raise
const function raise(loc: Syntax.Location, msg: string)
	error({ location = loc, message = msg } :: Syntax.ParseError, 0)
end

-- from Parser.cpp:report
const function report(loc: Syntax.Location, fmt: string, ...: unknown)
	if #ParseErrors > 0 and locations_equal(ParseErrors[#ParseErrors].location, loc) then
		return
	end

	const msg = string.format(fmt, ...)

	if LuauParseErrorLimit == 1 then
		raise(loc, msg)
	end

	if ParseErrors == EmptyArray then
		ParseErrors = {}
	end

	table.insert(ParseErrors, { location = loc, message = msg })

	if #ParseErrors >= LuauParseErrorLimit and not Options.noErrorLimit then
		raise(loc, `Reached error limit ({LuauParseErrorLimit})`)
	end
end

-- from Parser.cpp:expectAndConsumeFail
const function expect_and_consume_fail(type_: number, context: string?)
	const typeString = lexeme_to_string(type_)
	const lexString = lexeme_to_string(TokenType, TokenString, TokenCodepoint)

	if context then
		report(current_location(), "Expected %s when parsing %s, got %s", typeString, context, lexString)
	else
		report(current_location(), "Expected %s, got %s", typeString, lexString)
	end
end

-- from Parser.cpp:expectMatchAndConsumeFail
const function expect_match_and_consume_fail(
	type_: number,
	begin_type: number,
	LineNumber: number,
	column: number,
	extra: string?
)
	const typeString = lexeme_to_string(type_)
	const matchString = lexeme_to_string(begin_type)
	const currString = lexeme_to_string(TokenType, TokenString, TokenCodepoint)

	if TokenStartLine == LineNumber then
		report(
			current_location(),
			"Expected %s (to close %s at column %d), got %s%s",
			typeString,
			matchString,
			column + 1,
			currString,
			extra or ""
		)
	else
		report(
			current_location(),
			"Expected %s (to close %s at line %d), got %s%s",
			typeString,
			matchString,
			LineNumber + 1,
			currString,
			extra or ""
		)
	end
end

-- from Parser.cpp:expectAndConsume
const function expect_and_consume(type_: number, context: string?): boolean
	if TokenType ~= type_ then
		expect_and_consume_fail(type_, context)

		if NextType == type_ then
			next_lexeme()
			next_lexeme()
		end

		return false
	end

	next_lexeme()

	return true
end

-- from Parser.cpp:expectMatchAndConsume
const function expect_match_and_consume(
	value: number,
	begin_type: number,
	LineNumber: number,
	column: number,
	searchForMissing: boolean?
): boolean
	if TokenType ~= value then
		expect_match_and_consume_fail(value, begin_type, LineNumber, column)

		if searchForMissing then
			const currentLine = PreviousEndLine
			local type_ = TokenType

			while currentLine == TokenStartLine and type_ ~= value and MatchRecoveryStopOnToken[type_] == 0 do
				next_lexeme()
				type_ = TokenType
			end

			if type_ == value then
				next_lexeme()

				return true
			end
		else
			if NextType == value then
				next_lexeme()
				next_lexeme()

				return true
			end
		end

		return false
	end

	next_lexeme()

	return true
end

-- from Parser.cpp:expectMatchEndAndConsume
const function expect_match_end_and_consume(type_: number, begin_type: number, line: number, column: number): boolean
	if TokenType ~= type_ then
		if SuspectType ~= Eof and SuspectLine > line then
			expect_match_and_consume_fail(type_, begin_type, line, column,
				string.format(
				"; did you forget to close %s at line %d?",
				lexeme_to_string(SuspectType, TokenString, TokenCodepoint),
				SuspectLine + 1
				)
			)
		else
			expect_match_and_consume_fail(type_, begin_type, line, column)
		end

		if NextType == type_ then
			next_lexeme()
			next_lexeme()

			return true
		end

		return false
	end

	if TokenStartLine ~= line and TokenStartColumn ~= column and SuspectLine < line then
		SuspectLine = line
		SuspectType = begin_type
	end

	next_lexeme()

	return true
end

-- from Parser.cpp:reportStatError
const function report_stat_error(
	location: Syntax.Location,
	exprs: { Syntax.AstExpr },
	stats: { Syntax.AstStat },
	fmt: string,
	...: unknown
): Syntax.AstStatError
	report(location, fmt, ...)

	return {
		kind = "StatError",
		location = location,
		expressions = exprs,
		statements = stats,
		messageIndex = #ParseErrors,
	}
end

-- from Parser.cpp:reportExprError
const function report_expr_error(
	location: Syntax.Location,
	exprs: { Syntax.AstExpr },
	fmt: string,
	...: unknown
): Syntax.AstExprError
	report(location, fmt, ...)

	return {
		kind = "ExprError",
		location = location,
		expressions = exprs,
		messageIndex = #ParseErrors,
	}
end

-- from Parser.cpp:reportTypeError
const function report_type_error(
	location: Syntax.Location,
	types: { Syntax.AstType },
	fmt: string,
	...: unknown
): Syntax.AstTypeError
	report(location, fmt, ...)

	return {
		kind = "TypeError",
		location = location,
		types = types,
		isMissing = false,
		messageIndex = #ParseErrors,
	}
end

-- from Parser.cpp:reportMissingTypeError
const function report_missing_type_error(
	parseErrorLocation: Syntax.Location,
	astErrorLocation: Syntax.Location,
	fmt: string,
	...: unknown
): Syntax.AstTypeError
	report(parseErrorLocation, fmt, ...)

	return {
		kind = "TypeError",
		location = astErrorLocation,
		types = EmptyArray :: { Syntax.AstType },
		isMissing = true,
		messageIndex = #ParseErrors,
	}
end

-- from Parser.cpp:reportNameError
const function report_name_error(context: string?)
	const currString = lexeme_to_string(TokenType, TokenString, TokenCodepoint)

	if context then
		report(current_location(), "Expected identifier when parsing %s, got %s", context, currString)
	else
		report(current_location(), "Expected identifier, got %s", currString)
	end
end

-- from Parser.cpp:restoreLocals
const function restore_locals(offset: number)
	for i = #LocalStack, offset + 1, -1 do
		const l = LocalStack[i] :: Syntax.AstLocal

		LocalMap[l.name] = l.shadow
	end

	for i = #LocalStack, offset + 1, -1 do
		LocalStack[i] = nil
	end
end

-- from Parser.cpp:pushLocal
const function push_local(binding: Syntax.Binding): Syntax.AstLocal
	const name = binding.name.value
	const shadow = LocalMap[name]

	const local_ = {
		name = name,
		location = binding.location,
		shadow = shadow,
		functionDepth = #FunctionStack - 1,
		loopDepth = FunctionStack[#FunctionStack].LoopDepth,
		annotation = binding.annotation,
		isConst = binding.isConst == true,
		isExported = false,
	} :: Syntax.AstLocal

	LocalMap[name] = local_
	table.insert(LocalStack, local_)

	return local_
end

-- from Parser.cpp:incrementRecursionCounter
const function increment_recursion_counter(context: string)
	RecursionCounter += 1

	if RecursionCounter > LuauRecursionLimit then
		raise(current_location(), `Exceeded allowed recursion depth; simplify your {context} to make the code compile`)
	end
end

-- from Parser.cpp:isExprLValue
const function is_expr_lvalue(expr: Syntax.AstExpr): boolean
	if expr.kind == "ExprLocal" then
		const local_ = expr["local"]

		return local_.isConst ~= true
	end

	return ExprLValues[expr.kind] == true
end

-- from Parser.cpp:reportLValueError
const function report_lvalue_error(expr: Syntax.AstExpr): Syntax.AstExprError
	if expr.kind == "ExprLocal" and expr["local"].isConst == true then
		return report_expr_error(
			expr.location,
			{ expr },
			"Variable '%s' is constant and may not be reassigned",
			expr["local"].name
		)
	end

	return report_expr_error(expr.location, { expr }, "Assigned expression must be a variable or a field")
end

local TypeFunctionDepth = 0

const Parser = {} :: ParserMethods

-- from Parser.cpp:parseNameOpt
const function parse_name_scalars(context: string?): (string?, number, number, number, number)
	if TokenType ~= Name then
		report_name_error(context)

		return nil, TokenStartLine, TokenStartColumn, TokenStartLine, TokenStartColumn
	end

	const name = TokenString :: string
	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const endLine, endColumn = TokenEndLine, TokenEndColumn

	next_lexeme()

	return name, startLine, startColumn, endLine, endColumn
end

-- from Parser.cpp:parseNameOpt
const function parse_name_opt(context: string?): Syntax.Binding?
	const name, startLine, startColumn, endLine, endColumn = parse_name_scalars(context)

	if not name then
		return nil
	end

	const result = {
		name = { value = name },
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
	} :: Syntax.Binding

	return result
end

-- from Parser.cpp:parseTypeSuffix
const function parse_type_suffix(type_: Syntax.AstType?, beginLine: number, beginColumn: number): Syntax.AstType
	const parts = {} :: { Syntax.AstType }

	if type_ then
		table.insert(parts, type_)
	end

	increment_recursion_counter("type annotation")

	local isUnion = false
	local isIntersection = false
	local optionalCount = 0

	const separatorPositions: { Syntax.Position }? = if StoreCstData then {} else nil
	local leadingPosition: Syntax.Position? = nil

	while true do
		const t = TokenType
		const separatorLine, separatorColumn = TokenStartLine, TokenStartColumn

		if t == Pipe then
			next_lexeme()

			const oldRecursion = RecursionCounter

			const typePart = (Parser.parse_simple_type(false, false))
			if typePart then
				table.insert(parts, typePart)
			end

			RecursionCounter = oldRecursion

			isUnion = true

			if separatorPositions then
				const separatorPosition = vector.create(separatorLine, separatorColumn)

				if type_ == nil and not leadingPosition then
					leadingPosition = separatorPosition
				else
					table.insert(separatorPositions, separatorPosition)
				end
			end
		elseif t == Question then
			const loc = current_location()

			next_lexeme()

			table.insert(parts, { kind = "TypeOptional", location = loc } :: Syntax.AstTypeOptional)

			optionalCount += 1
			isUnion = true
		elseif t == Ampersand then
			next_lexeme()

			const oldRecursion = RecursionCounter

			const typePart = (Parser.parse_simple_type(false, false))
			if typePart then
				table.insert(parts, typePart)
			end

			RecursionCounter = oldRecursion

			isIntersection = true

			if separatorPositions then
				const separatorPosition = vector.create(separatorLine, separatorColumn)

				if type_ == nil and not leadingPosition then
					leadingPosition = separatorPosition
				else
					table.insert(separatorPositions, separatorPosition)
				end
			end
		elseif t == Dot3 then
			report(current_location(), "Unexpected '...' after type annotation")
			next_lexeme()
		else
			break
		end

		if #parts > LuauTypeLengthLimit + optionalCount then
			raise(parts[#parts].location, "Exceeded allowed type length; simplify your type annotation to make the code compile")
		end
	end

	if #parts == 1 and not isUnion and not isIntersection then
		return parts[1]
	end

	if isUnion and isIntersection then
		return report_type_error(
			{
				begin = vector.create(beginLine, beginColumn),
				end_ = parts[#parts].location.end_,
			},
			parts,
			"Mixing union and intersection types is not allowed; consider wrapping in parentheses."
		)
	end

	const loc = {
		begin = vector.create(beginLine, beginColumn),
		end_ = parts[#parts].location.end_,
	}

	if isUnion then
		const node = { kind = "TypeUnion", location = loc, types = parts } :: Syntax.AstTypeUnion

		if separatorPositions then
			node.cstNode = {
				kind = "CstTypeUnion",
				leadingPosition = leadingPosition,
				separatorPositions = separatorPositions,
			}
		end

		return node
	end

	if isIntersection then
		const node = { kind = "TypeIntersection", location = loc, types = parts } :: Syntax.AstTypeIntersection

		if separatorPositions then
			node.cstNode = {
				kind = "CstTypeIntersection",
				leadingPosition = leadingPosition,
				separatorPositions = separatorPositions,
			}
		end

		return node
	end

	return parts[1]
end

-- from Parser.cpp:parseType
const function parse_type(inDeclarationContext: boolean?): Syntax.AstType
	const oldRec = RecursionCounter

	const beginLine, beginColumn = TokenStartLine, TokenStartColumn

	local type_: Syntax.AstType? = nil

	if TokenType ~= Pipe and TokenType ~= Ampersand then
		type_ = Parser.parse_simple_type(false, inDeclarationContext or false)
		RecursionCounter = oldRec
	end

	const typeWithSuffix = parse_type_suffix(type_, beginLine, beginColumn)

	RecursionCounter = oldRec

	return typeWithSuffix
end

-- from Parser.cpp:parseOptionalType
const function parse_optional_type(): Syntax.AstType?
	if TokenType == Colon then
		next_lexeme()

		return parse_type(false)
	else
		return nil
	end
end

-- from Parser.cpp:parseBinding
const function parse_binding(isConst: boolean?): Syntax.Binding
	const tokenEndLine, tokenEndColumn = TokenEndLine, TokenEndColumn
	const parsedName, startLine, startColumn, parsedEndLine, parsedEndColumn = parse_name_scalars("variable name")
	const name = parsedName or "%error-id%"
	const endLine = if parsedName then parsedEndLine else tokenEndLine
	const endColumn = if parsedName then parsedEndColumn else tokenEndColumn

	const colonPos = if StoreCstData and TokenType == Colon then vector.create(TokenStartLine, TokenStartColumn) else nil
	const annotation = parse_optional_type()

	return {
		name = { value = name },
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		annotation = annotation,
		colonPosition = colonPos,
		isConst = isConst == true,
	} :: Syntax.Binding
end

-- from Parser.cpp:parseVariadicArgumentTypePack
const function parse_variadic_argument_type_pack(): Syntax.AstTypePackVariadic | Syntax.AstTypePackGeneric
	if TokenType == Name and NextType == Dot3 then
		const name, startLine, startColumn = parse_name_scalars("generic name")
		const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
		const endLine, endColumn = TokenEndLine, TokenEndColumn

		expect_and_consume(Dot3, "generic type pack annotation")

		const node = {
			kind = "TypePackGeneric",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = vector.create(endLine, endColumn),
			},
			genericName = name :: string,
		} :: Syntax.AstTypePackGeneric

		if StoreCstData then
			node.cstNode = {
				kind = "CstTypePackGeneric",
				ellipsisPosition = vector.create(endStartLine, endStartColumn),
			}
		end

		return node
	else
		const varTy = parse_type(false)

		return {
			kind = "TypePackVariadic",
			location = varTy.location,
			variadicType = varTy,
		}
	end
end

-- from Parser.cpp:parseBindingList
const function parse_binding_list(
	result: { Syntax.Binding },
	allowDot3: boolean,
	commaPositions: { Syntax.Position }?,
	initialComma: Syntax.Position?,
	varargAnnotColonPos: { Syntax.Position? }?,
	isConst: boolean?
): (boolean, Syntax.Location?, Syntax.AstTypePack?)
	const localCommaPositions: { Syntax.Position }? = if commaPositions then {} else nil

	if localCommaPositions and initialComma then
		table.insert(localCommaPositions, initialComma)
	end

	while true do
		if TokenType == Dot3 and allowDot3 then
			const varargLocation = current_location()

			next_lexeme()

			local tailAnnotation: Syntax.AstTypePack? = nil

			if TokenType == Colon then
				if varargAnnotColonPos then
					varargAnnotColonPos[1] = vector.create(TokenStartLine, TokenStartColumn)
				end

				next_lexeme()
				tailAnnotation = parse_variadic_argument_type_pack()
			end

			if commaPositions and localCommaPositions then
				for _, v in localCommaPositions do
					table.insert(commaPositions, v)
				end
			end

			return true, varargLocation, tailAnnotation
		end

		table.insert(result, parse_binding(isConst))

		if TokenType ~= Comma then
			break
		end

		if localCommaPositions then
			table.insert(localCommaPositions, vector.create(TokenStartLine, TokenStartColumn))
		end

		next_lexeme()
	end

	if commaPositions and localCommaPositions then
		for _, v in localCommaPositions do
			table.insert(commaPositions, v)
		end
	end

	return false, nil, nil
end

-- from Parser.cpp:parseBlockNoScope
const function parse_block_no_scope(): Syntax.AstStatBlock
	const body: { Syntax.AstStat } = {}

	const prevPos = vector.create(PreviousEndLine, PreviousEndColumn)

	while not BlockFollow[TokenType] do
		const oldRecursion = RecursionCounter

		increment_recursion_counter("block")

		const stat = Parser.parse_stat()

		RecursionCounter = oldRecursion

		if TokenType == Semicolon then
			next_lexeme()
			stat.hasSemicolon = true

			stat.location = { begin = stat.location.begin, end_ = vector.create(PreviousEndLine, PreviousEndColumn) }
		end

		table.insert(body, stat)

		if stat.kind == "StatBreak" or stat.kind == "StatContinue" or stat.kind == "StatReturn" then
			break
		end
	end

	return {
		kind = "StatBlock",
		location = {
			begin = prevPos,
			end_ = vector.create(TokenStartLine, TokenStartColumn),
		},
		body = body,
		hasEnd = true,
	} :: Syntax.AstStatBlock
end

-- from Parser.cpp:parseBlock
const function parse_block(): Syntax.AstStatBlock
	const localsBegin = #LocalStack
	const result = parse_block_no_scope()

	restore_locals(localsBegin)

	return result
end

-- from Parser.cpp:parseElseBody
const function parse_else_body(
	thenbody: Syntax.AstStatBlock,
	matchThenType: number,
	matchThenLine: number,
	matchThenColumn: number
): (Syntax.AstStat?, number, number, Syntax.Location?)
	if TokenType == ReservedElseif then
		thenbody.hasEnd = true

		const oldRecursionCount = RecursionCounter

		increment_recursion_counter("elseif")

		const elseLocation = current_location()
		const elsebody = Parser.parse_if()

		RecursionCounter = oldRecursionCount

		return elsebody, elsebody.location.end_.x, elsebody.location.end_.y, elseLocation
	end

	local elsebody: Syntax.AstStat? = nil
	local elseLocation: Syntax.Location? = nil
	local matchType, matchLine, matchColumn = matchThenType, matchThenLine, matchThenColumn

	if TokenType == ReservedElse then
		thenbody.hasEnd = true
		elseLocation = current_location()
		matchType, matchLine, matchColumn = TokenType, TokenStartLine, TokenStartColumn

		const elseEndLine, elseEndColumn = TokenEndLine, TokenEndColumn

		next_lexeme()

		const body = parse_block()

		body.location.begin = vector.create(elseEndLine, elseEndColumn)
		elsebody = body
	end

	const endLine, endColumn = TokenEndLine, TokenEndColumn

	const hasEnd = expect_match_end_and_consume(ReservedEnd, matchType, matchLine, matchColumn)

	if elsebody then
		if elsebody.kind == "StatBlock" then
			elsebody.hasEnd = hasEnd
		end
	else
		thenbody.hasEnd = hasEnd
	end

	return elsebody, endLine, endColumn, elseLocation
end

-- from Parser.cpp:parseIfLocalCondition
const function parse_if_local_condition(startLine: number, startColumn: number): Syntax.AstStatIf
	const conditionIsConst = TokenType == Name and TokenString == "const"
	const conditionKeywordLocation = current_location()

	next_lexeme()

	const binding = parse_binding(conditionIsConst)

	if TokenType == Comma then
		report(current_location(), "Expected '=' after variable name in 'if local', got ','; only a single binding is allowed")
	end

	local conditionEqualsLocation: Syntax.Location? = nil

	if TokenType == Assign then
		conditionEqualsLocation = current_location()
	end

	expect_and_consume(Assign, "if local declaration")

	const cond = Parser.parse_expr()

	const localsBegin = #LocalStack
	const conditionLocal = push_local(binding)

	const matchThenType = TokenType
	const matchThenLine, matchThenColumn = TokenStartLine, TokenStartColumn
	const matchThenEndLine, matchThenEndColumn = TokenEndLine, TokenEndColumn

	local thenLocation: Syntax.Location? = nil

	if expect_and_consume(ReservedThen, "if statement") then
		thenLocation = {
			begin = vector.create(matchThenLine, matchThenColumn),
			end_ = vector.create(matchThenEndLine, matchThenEndColumn),
		}
	end

	const thenbody = parse_block()

	restore_locals(localsBegin)

	const elsebody, endLine, endColumn, elseLocation =
		parse_else_body(thenbody, matchThenType, matchThenLine, matchThenColumn)

	const node = {
		kind = "StatIf",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		condition = cond,
		thenbody = thenbody,
		elsebody = elsebody,
		thenLocation = thenLocation,
		elseLocation = elseLocation,
		conditionLocal = conditionLocal,
		conditionIsConst = conditionIsConst,
		conditionKeywordLocation = conditionKeywordLocation,
		conditionEqualsLocation = conditionEqualsLocation,
	} :: Syntax.AstStatIf

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatIf",
			annotationColonPosition = binding.colonPosition,
		}
	end

	return node
end

-- from Parser.cpp:parseWhileLocalCondition
const function parse_while_local_condition(startLine: number, startColumn: number): Syntax.AstStatWhile
	const conditionIsConst = TokenType == Name and TokenString == "const"
	const conditionKeywordLocation = current_location()

	next_lexeme()

	const binding = parse_binding(conditionIsConst)

	if TokenType == Comma then
		report(current_location(), "Expected '=' after variable name in 'while local', got ','; only a single binding is allowed")
	end

	local conditionEqualsLocation: Syntax.Location? = nil

	if TokenType == Assign then
		conditionEqualsLocation = current_location()
	end

	expect_and_consume(Assign, "while local declaration")

	const cond = Parser.parse_expr()

	const matchDoType = TokenType
	const matchDoLine, matchDoColumn = TokenStartLine, TokenStartColumn
	const matchDoEndLine, matchDoEndColumn = TokenEndLine, TokenEndColumn

	const hasDo = expect_and_consume(ReservedDo, "while loop")

	const localsBegin = #LocalStack
	const conditionLocal = push_local(binding)

	FunctionStack[#FunctionStack].LoopDepth += 1

	const body = parse_block()

	FunctionStack[#FunctionStack].LoopDepth -= 1

	restore_locals(localsBegin)

	const endLine, endColumn = TokenEndLine, TokenEndColumn

	body.hasEnd = expect_match_end_and_consume(ReservedEnd, matchDoType, matchDoLine, matchDoColumn)

	const node = {
		kind = "StatWhile",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		condition = cond,
		body = body,
		hasDo = hasDo,
		doLocation = {
			begin = vector.create(matchDoLine, matchDoColumn),
			end_ = vector.create(matchDoEndLine, matchDoEndColumn),
		},
		conditionLocal = conditionLocal,
		conditionIsConst = conditionIsConst,
		conditionKeywordLocation = conditionKeywordLocation,
		conditionEqualsLocation = conditionEqualsLocation,
	} :: Syntax.AstStatWhile

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatWhile",
			annotationColonPosition = binding.colonPosition,
		}
	end

	return node
end

-- from Parser.cpp:parseWhile
const function parse_while(): Syntax.AstStatWhile
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	next_lexeme()

	if TokenType == ReservedLocal or (TokenType == Name and TokenString == "const" and NextType == Name) then
		return parse_while_local_condition(startLine, startColumn)
	end

	const cond = Parser.parse_expr()

	const matchDoType = TokenType
	const matchDoLine, matchDoColumn = TokenStartLine, TokenStartColumn
	const matchDoEndLine, matchDoEndColumn = TokenEndLine, TokenEndColumn

	const hasDo = expect_and_consume(ReservedDo, "while loop")

	FunctionStack[#FunctionStack].LoopDepth += 1

	const body = parse_block()

	FunctionStack[#FunctionStack].LoopDepth -= 1

	const endLine, endColumn = TokenEndLine, TokenEndColumn

	body.hasEnd = expect_match_end_and_consume(ReservedEnd, matchDoType, matchDoLine, matchDoColumn)

	return {
		kind = "StatWhile",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		condition = cond,
		body = body,
		hasDo = hasDo,
		doLocation = {
			begin = vector.create(matchDoLine, matchDoColumn),
			end_ = vector.create(matchDoEndLine, matchDoEndColumn),
		},
	} :: Syntax.AstStatWhile
end

-- from Parser.cpp:parseRepeat
const function parse_repeat(): Syntax.AstStatRepeat
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	const Repeat_type = TokenType
	const Repeat_start_line, Repeat_start_col = TokenStartLine, TokenStartColumn

	next_lexeme()

	const localsBegin = #LocalStack

	FunctionStack[#FunctionStack].LoopDepth += 1

	const body = parse_block_no_scope()

	FunctionStack[#FunctionStack].LoopDepth -= 1

	local untilLine, untilColumn = 0, 0
	const hasUntil = expect_match_end_and_consume(ReservedUntil, Repeat_type, Repeat_start_line, Repeat_start_col)

	body.hasEnd = hasUntil

	if hasUntil then
		untilLine, untilColumn = PreviousStartLine, PreviousStartColumn
	end

	const cond = Parser.parse_expr()

	restore_locals(localsBegin)

	const node = {
		kind = "StatRepeat",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = cond.location.end_,
		},
		condition = cond,
		body = body,
		hasUntil = hasUntil,
	} :: Syntax.AstStatRepeat

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatRepeat",
			untilPosition = vector.create(untilLine, untilColumn),
		}
	end

	return node
end

-- from Parser.cpp:parseDo
const function parse_do(): Syntax.AstStatBlock
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	const Do_type = TokenType
	const Do_start_line, Do_start_col = TokenStartLine, TokenStartColumn

	next_lexeme()

	const statsStartLine, statsStartColumn = TokenStartLine, TokenStartColumn

	const body = parse_block()

	body.location.begin = vector.create(startLine, startColumn)

	const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
	const endLine, endColumn = TokenEndLine, TokenEndColumn

	body.hasEnd = expect_match_end_and_consume(ReservedEnd, Do_type, Do_start_line, Do_start_col)

	if body.hasEnd then
		body.location.end_ = vector.create(endLine, endColumn)
	end

	if StoreCstData then
		body.cstNode = {
			kind = "CstStatDo",
			statsStart = vector.create(statsStartLine, statsStartColumn),
			endPosition = if body.hasEnd
				then vector.create(endStartLine, endStartColumn)
				else vector.create(0, 0),
		} :: Syntax.CstStatDo
	end

	return body
end

-- from Parser.cpp:parseBreak
const function parse_break(): Syntax.AstStatBreak | Syntax.AstStatError
	const start = current_location()

	next_lexeme()

	if FunctionStack[#FunctionStack].LoopDepth == 0 then
		return report_stat_error(
			start,
			{},
			{ { kind = "StatBreak", location = start } },
			"break statement must be inside a loop"
		)
	end

	return {
		kind = "StatBreak",
		location = start,
	}
end

-- from Parser.cpp:parseContinue
const function parse_continue(start: Syntax.Location): Syntax.AstStatContinue | Syntax.AstStatError
	if FunctionStack[#FunctionStack].LoopDepth == 0 then
		return report_stat_error(
			start,
			{},
			{ { kind = "StatContinue", location = start } },
			"continue statement must be inside a loop"
		)
	end

	return {
		kind = "StatContinue",
		location = start,
	}
end

-- from Parser.cpp:extractAnnotationColonPositions
const function extract_annotation_colon_positions(bindings: { Syntax.Binding }): { Syntax.Position? }
	const positions: { Syntax.Position? } = {}

	for i, binding in bindings do
		positions[i] = binding.colonPosition
	end

	return positions
end

-- from Parser.cpp:parseExprList
const function parse_expr_list(result: { Syntax.AstExpr }, commaPositions: { Syntax.Position }?)
	table.insert(result, Parser.parse_expr())

	while TokenType == Comma do
		if commaPositions then
			table.insert(commaPositions, vector.create(TokenStartLine, TokenStartColumn))
		end

		next_lexeme()

		if TokenType == CloseParen then
			report(current_location(), "Expected expression after ',' but got ')' instead")

			break
		end

		table.insert(result, Parser.parse_expr())
	end
end

-- from Parser.cpp:parseFor
const function parse_for(): Syntax.AstStatFor | Syntax.AstStatForIn
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	next_lexeme()

	const varname = parse_binding()

	if TokenType == Assign then
		const equalsPosition = if StoreCstData then vector.create(TokenStartLine, TokenStartColumn) else nil

		next_lexeme()

		const from = Parser.parse_expr()

		local endCommaPosition: Syntax.Position? = if StoreCstData then vector.create(0, 0) else nil

		if expect_and_consume(Comma, "index range") then
			if endCommaPosition then
				endCommaPosition = vector.create(PreviousStartLine, PreviousStartColumn)
			end
		end

		const to = Parser.parse_expr()

		local stepCommaPosition: Syntax.Position? = nil
		local step: Syntax.AstExpr? = nil

		if TokenType == Comma then
			if StoreCstData then
				stepCommaPosition = vector.create(TokenStartLine, TokenStartColumn)
			end

			next_lexeme()
			step = Parser.parse_expr()
		end

		const Do_type = TokenType

		const Do_start_line, Do_start_col = TokenStartLine, TokenStartColumn
		const Do_end_line, Do_end_col = TokenEndLine, TokenEndColumn

		const hasDo = expect_and_consume(ReservedDo, "for loop")

		const localsBegin = #LocalStack

		FunctionStack[#FunctionStack].LoopDepth += 1

		const var = push_local(varname)

		const body = parse_block()

		FunctionStack[#FunctionStack].LoopDepth -= 1
		restore_locals(localsBegin)

		const end_ = vector.create(TokenEndLine, TokenEndColumn)
		const hasEnd = expect_match_end_and_consume(ReservedEnd, Do_type, Do_start_line, Do_start_col)

		body.hasEnd = hasEnd

		const node = {
			kind = "StatFor",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = end_,
			},
			var = var,
			from = from,
			to = to,
			step = step,
			body = body,
			hasDo = hasDo,
			doLocation = {
				begin = vector.create(Do_start_line, Do_start_col),
				end_ = vector.create(Do_end_line, Do_end_col),
			},
		} :: Syntax.AstStatFor

		if equalsPosition and endCommaPosition then
			node.cstNode = {
				kind = "CstStatFor",
				annotationColonPosition = varname.colonPosition,
				equalsPosition = equalsPosition,
				endCommaPosition = endCommaPosition,
				stepCommaPosition = stepCommaPosition,
			}
		end

		return node
	else
		const names = { varname }
		const varsCommaPosition: { Syntax.Position }? = if StoreCstData then {} else nil

		if TokenType == Comma then
			const initialCommaPos = if StoreCstData then vector.create(TokenStartLine, TokenStartColumn) else nil

			next_lexeme()
			parse_binding_list(names, false, varsCommaPosition, initialCommaPos)
		end

		const inLocation = current_location()
		const hasIn = expect_and_consume(ReservedIn, "for loop")

		const values: { Syntax.AstExpr } = {}

		const valuesCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

		parse_expr_list(values, valuesCommaPositions)

		const Do_type = TokenType

		const Do_start_line, Do_start_col = TokenStartLine, TokenStartColumn
		const Do_end_line, Do_end_col = TokenEndLine, TokenEndColumn

		const hasDo = expect_and_consume(ReservedDo, "for loop")

		const localsBegin = #LocalStack

		FunctionStack[#FunctionStack].LoopDepth += 1

		const vars = {} :: { Syntax.AstLocal }

		for _, binding in names do
			table.insert(vars, push_local(binding))
		end

		const body = parse_block()

		FunctionStack[#FunctionStack].LoopDepth -= 1
		restore_locals(localsBegin)

		const end_ = vector.create(TokenEndLine, TokenEndColumn)

		const hasEnd = expect_match_end_and_consume(ReservedEnd, Do_type, Do_start_line, Do_start_col)

		body.hasEnd = hasEnd

		const node = {
			kind = "StatForIn",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = end_,
			},
			vars = vars,
			values = values,
			body = body,
			hasIn = hasIn,
			inLocation = inLocation,
			hasDo = hasDo,
			doLocation = {
				begin = vector.create(Do_start_line, Do_start_col),
				end_ = vector.create(Do_end_line, Do_end_col),
			},
		} :: Syntax.AstStatForIn

		if varsCommaPosition and valuesCommaPositions then
			node.cstNode = {
				kind = "CstStatForIn",
				varsAnnotationColonPositions = extract_annotation_colon_positions(names),
				varsCommaPositions = varsCommaPosition,
				valuesCommaPositions = valuesCommaPositions,
			}
		end

		return node
	end
end

-- from Parser.cpp:parseNameExpr
const function parse_name_expr(context: string): Syntax.AstExprLocal | Syntax.AstExprGlobal | Syntax.AstExprError
	const name, startLine, startColumn, endLine, endColumn = parse_name_scalars(context)

	if not name then
		return {
			kind = "ExprError",
			location = current_location(),
			expressions = {},
			messageIndex = #ParseErrors,
		}
	end

	const nameLocation = {
		begin = vector.create(startLine, startColumn),
		end_ = vector.create(endLine, endColumn),
	}
	const local_ = LocalMap[name]
	if local_ then
		if local_.functionDepth < (TypeFunctionDepth or 0) then
			return report_expr_error(current_location(), {}, "Type function cannot reference outer local '%s'", local_.name)
		end

		return {
			kind = "ExprLocal",
			location = nameLocation,
			["local"] = local_,
			upvalue = local_.functionDepth ~= (#FunctionStack - 1),
		}
	end

	return {
		kind = "ExprGlobal",
		location = nameLocation,
		name = name,
	}
end

-- from Parser.cpp:parseFunctionName
const function parse_function_name(): (Syntax.AstExprIndexName, boolean, string?)
	local hasSelf = false
	local debugname = if TokenType == Name then TokenString else nil

	local expr = parse_name_expr("function name")

	const oldRecursionCount = RecursionCounter

	while TokenType == Dot do
		const opPosition = vector.create(TokenStartLine, TokenStartColumn)

		next_lexeme()

		const nameParsed, startLine, startColumn, endLine, endColumn = parse_name_scalars("field name")


		const name = nameParsed or "%error-id%"

		const nameLocation = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		}

		debugname = name

		expr = {
			kind = "ExprIndexName",
			location = {
				begin = expr.location.begin,
				end_ = nameLocation.end_,
			},
			expr = expr,
			index = name,
			indexLocation = nameLocation,
			opPosition = opPosition,
			op = 46,
		}

		increment_recursion_counter("function name")
	end

	RecursionCounter = oldRecursionCount

	if TokenType == Colon then
		const opPosition = vector.create(TokenStartLine, TokenStartColumn)

		next_lexeme()

		const nameParsed, startLine, startColumn, endLine, endColumn = parse_name_scalars("method name")


		const name = nameParsed or "%error-id%"

		const nameLocation = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		}

		debugname = name

		expr = {
			kind = "ExprIndexName",
			location = {
				begin = expr.location.begin,
				end_ = nameLocation.end_,
			},
			expr = expr,
			index = name,
			indexLocation = nameLocation,
			opPosition = opPosition,
			op = 58,
		}

		hasSelf = true
	end

	return expr :: Syntax.AstExprIndexName, hasSelf, debugname
end

-- from Parser.cpp:shouldParseTypePack
const function should_parse_type_pack()
	const t = TokenType

	if t == Dot3 then
		return true
	end

	if t == Name and NextType == Dot3 then
		return true
	end

	return false
end

-- from Parser.cpp:parseTypePack
const function parse_type_pack(): Syntax.AstTypePackVariadic | Syntax.AstTypePackGeneric
	if TokenType == Dot3 then
		const startLine, startColumn = TokenStartLine, TokenStartColumn

		next_lexeme()

		const varTy = parse_type(false)

		return {
			kind = "TypePackVariadic",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = varTy.location.end_,
			},
			variadicType = varTy,
		}
	elseif TokenType == Name and NextType == Dot3 then
		const name, startLine, startColumn = parse_name_scalars("generic name")
		const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
		const endLine, endColumn = TokenEndLine, TokenEndColumn

		expect_and_consume(Dot3, "generic type pack annotation")

		const node = {
			kind = "TypePackGeneric",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = vector.create(endLine, endColumn),
			},
			genericName = name :: string,
		}

		if StoreCstData then
			node.cstNode = {
				kind = "CstTypePackGeneric",
				ellipsisPosition = vector.create(endStartLine, endStartColumn),
			}
		end

		return node :: Syntax.AstTypePackGeneric
	end

	error("parse_type_pack can't be called if should_parse_type_pack() returned false")
end

-- from Parser.cpp:parseSimpleTypeOrPack
const function parse_simple_type_or_pack(): (Syntax.AstType?, Syntax.AstTypePack?)
	const oldRec = RecursionCounter

	const beginLine, beginColumn = TokenStartLine, TokenStartColumn

	const type_, typePack = Parser.parse_simple_type(true, false)

	if typePack then
		return nil, typePack
	end

	RecursionCounter = oldRec

	return parse_type_suffix(type_, beginLine, beginColumn), nil
end

-- from Parser.cpp:parseGenericTypeList
const function parse_generic_type_list(
	withDefaultValues: boolean,
	openPosRef: { Syntax.Position }?,
	commaPosRef: { Syntax.Position }?,
	closePosRef: { Syntax.Position }?
): ({ Syntax.AstGenericType }, { Syntax.AstGenericTypePack })
	if TokenType ~= Less then
		return EmptyArray :: { Syntax.AstGenericType }, EmptyArray :: { Syntax.AstGenericTypePack }
	end

	const names: { Syntax.AstGenericType } = {}
	const namePacks: { Syntax.AstGenericTypePack } = {}
	const localCommaPositions: { Syntax.Position }? = if commaPosRef then {} else nil

	if TokenType == Less then
		const begin_type = TokenType
		const begin_start_line, begin_start_col = TokenStartLine, TokenStartColumn

		if openPosRef then
			openPosRef[1] = vector.create(begin_start_line, begin_start_col)
		end

		next_lexeme()

		local seenPack = false
		local seenDefault = false

		while true do
			const nameLoc = current_location()
			local name = parse_name_scalars()

			name = name or "%error-id%"

			if TokenType == Dot3 or seenPack then
				seenPack = true

				local ellipsisLine, ellipsisColumn = 0, 0

				if TokenType ~= Dot3 then
					report(current_location(), "Generic types come before generic type packs")
				else
					ellipsisLine, ellipsisColumn = TokenStartLine, TokenStartColumn
					next_lexeme()
				end

				if withDefaultValues and TokenType == Assign then
					seenDefault = true

					const equalsLine, equalsColumn = TokenStartLine, TokenStartColumn

					next_lexeme()

					local typePack: Syntax.AstTypePack? = nil

					if should_parse_type_pack() then
						typePack = parse_type_pack()
					else
						const type_, pack_ = parse_simple_type_or_pack()

						if type_ then
							report(type_.location, "Expected type pack after '=', got type")
						end

						typePack = pack_
					end

					const node = {
						kind = "GenericTypePack",
						location = nameLoc,
						name = name,
						defaultValue = typePack,
					} :: Syntax.AstGenericTypePack

					if StoreCstData then
						node.cstNode = {
							kind = "CstGenericTypePack",
							ellipsisPosition = vector.create(ellipsisLine, ellipsisColumn),
							defaultEqualsPosition = vector.create(equalsLine, equalsColumn),
						} :: Syntax.CstGenericTypePack
					end

					table.insert(namePacks, node)
				else
					if seenDefault then
						report(current_location(), "Expected default type pack after type pack name")
					end

					const node = {
						kind = "GenericTypePack",
						location = nameLoc,
						name = name,
						defaultValue = nil,
					} :: Syntax.AstGenericTypePack

					if StoreCstData then
						node.cstNode = {
							kind = "CstGenericTypePack",
							ellipsisPosition = vector.create(ellipsisLine, ellipsisColumn),
							defaultEqualsPosition = nil,
						} :: Syntax.CstGenericTypePack
					end

					table.insert(namePacks, node)
				end
			else
				if withDefaultValues and TokenType == Assign then
					seenDefault = true

					const equalsLine, equalsColumn = TokenStartLine, TokenStartColumn

					next_lexeme()

					const defaultType = parse_type()

					const node = {
						kind = "GenericType",
						location = nameLoc,
						name = name,
						defaultValue = defaultType,
					} :: Syntax.AstGenericType

					if StoreCstData then
						node.cstNode = {
							kind = "CstGenericType",
							defaultEqualsPosition = vector.create(equalsLine, equalsColumn),
						} :: Syntax.CstGenericType
					end

					table.insert(names, node)
				else
					if seenDefault then
						report(current_location(), "Expected default type after type name")
					end

					const node = {
						kind = "GenericType",
						location = nameLoc,
						name = name,
						defaultValue = nil,
					} :: Syntax.AstGenericType

					if StoreCstData then
						node.cstNode = {
							kind = "CstGenericType",
							defaultEqualsPosition = nil,
						} :: Syntax.CstGenericType
					end

					table.insert(names, node)
				end
			end

			if TokenType == Comma then
				if localCommaPositions then
					table.insert(localCommaPositions, vector.create(TokenStartLine, TokenStartColumn))
				end

				next_lexeme()

				if TokenType == Greater then
					report(current_location(), "Expected type after ',' but got '>' instead")

					break
				end
			else
				break
			end
		end

		if expect_match_and_consume(Greater, begin_type, begin_start_line, begin_start_col) and closePosRef then
			closePosRef[1] = vector.create(PreviousStartLine, PreviousStartColumn)
		end
	end

	if commaPosRef and localCommaPositions then
		for _, v in localCommaPositions do
			table.insert(commaPosRef, v)
		end
	end

	return names, namePacks
end

-- from Parser.cpp:parseOptionalReturnType
const function parse_optional_return_type(returnSpecifierPosRef: { Syntax.Position }?): Syntax.AstTypePack?
	if TokenType == Colon or TokenType == SkinnyArrow then
		if TokenType == SkinnyArrow then
			report(current_location(), "Function return type annotations are written after ':' instead of '->'")
		end

		if returnSpecifierPosRef then
			returnSpecifierPosRef[1] = vector.create(TokenStartLine, TokenStartColumn)
		end

		next_lexeme()

		const oldRecursion = RecursionCounter
		const res = Parser.parse_return_type()

		RecursionCounter = oldRecursion

		if TokenType == Comma then
			report(
				current_location(),
				"Expected a statement, got ','; did you forget to wrap the list of return types in parentheses?"
			)
			next_lexeme()
		end

		return res
	end

	return nil
end

-- from Parser.cpp:parseFunctionBody
const function prepare_function_arguments(start: Syntax.Location, hasself: boolean, args: { Syntax.Binding }): (Syntax.AstLocal?, { Syntax.AstLocal })
	local selfLocal: Syntax.AstLocal? = nil

	if hasself then
		selfLocal = push_local({
			name = { value = "self" },
			location = start,
			annotation = nil,
			colonPosition = nil,
		})
	end

	if #args == 0 then
		return selfLocal, EmptyArray :: { Syntax.AstLocal }
	end

	const vars: { Syntax.AstLocal } = {}

	for _, arg in args do
		table.insert(vars, push_local(arg))
	end

	return selfLocal, vars
end

-- from Parser.cpp:parseFunctionBody
const function parse_function_body(
	hasself: boolean,
	matchFunctionType: number,
	matchFunctionLine: number,
	matchFunctionColumn: number,
	matchFunctionEndLine: number,
	matchFunctionEndColumn: number,
	debugname: string?,
	localName: string?,
	localNameLocation: Syntax.Location?,
	attributes: Syntax.Attrs,
	cstAttrLists: { Syntax.CstAttrList }?,
	isConst: boolean?
): (Syntax.AstExprFunction, Syntax.AstLocal?)
	const matchFunctionLocation = {
		begin = vector.create(matchFunctionLine, matchFunctionColumn),
		end_ = vector.create(matchFunctionEndLine, matchFunctionEndColumn),
	}
	local start = matchFunctionLocation

	if #attributes > 0 then
		start = attributes[1].location
	end

	local cstNode: Syntax.CstExprFunction? = nil

	if StoreCstData then
		cstNode = {
			kind = "CstExprFunction",
			attrLists = cstAttrLists or {},
			functionKeywordPosition = matchFunctionLocation.begin,
			openGenericsPosition = vector.create(0, 0),
			genericsCommaPositions = {},
			closeGenericsPosition = vector.create(0, 0),
			argsAnnotationColonPositions = {},
			argsCommaPositions = {},
			varargAnnotationColonPosition = vector.create(0, 0),
			returnSpecifierPosition = vector.create(0, 0),
		} :: Syntax.CstExprFunction
	end

	const openGenPosRef = cstNode and { cstNode.openGenericsPosition } or nil
	const genCommaPosRef = cstNode and cstNode.genericsCommaPositions or nil
	const closeGenPosRef = cstNode and { cstNode.closeGenericsPosition } or nil

	const generics, genericPacks = parse_generic_type_list(false, openGenPosRef, genCommaPosRef, closeGenPosRef)

	if cstNode and openGenPosRef then
		cstNode.openGenericsPosition = openGenPosRef[1]
	end

	if cstNode and closeGenPosRef then
		cstNode.closeGenericsPosition = closeGenPosRef[1]
	end

	const Paren_type = TokenType
	const Paren_line = TokenStartLine
	const Paren_col = TokenStartColumn

	expect_and_consume(OpenParen, "function")

	MatchRecoveryStopOnToken[CloseParen] += 1

	local args = EmptyArray :: { Syntax.Binding }
	local vararg = false
	local varargLocation: Syntax.Location? = nil
	local varargAnnotation: Syntax.AstTypePack? = nil

	if TokenType ~= CloseParen then
		args = {}

		const vaAnnotPosRef = cstNode and { cstNode.varargAnnotationColonPosition :: Syntax.Position? } or nil

		vararg, varargLocation, varargAnnotation =
			parse_binding_list(args, true, if cstNode then cstNode.argsCommaPositions else nil, nil, vaAnnotPosRef, false)

		if cstNode and vaAnnotPosRef then
			cstNode.varargAnnotationColonPosition = vaAnnotPosRef[1]
		end
	end

	local argLocation: Syntax.Location? = nil

	if Paren_type == 40 and TokenType == CloseParen then
		argLocation = {
			begin = vector.create(Paren_line, Paren_col),
			end_ = vector.create(TokenEndLine, TokenEndColumn),
		}
	end

	expect_match_and_consume(CloseParen, Paren_type, Paren_line, Paren_col, true)
	MatchRecoveryStopOnToken[CloseParen] -= 1

	const retSpecPosRef = cstNode and { cstNode.returnSpecifierPosition } or nil
	const typelist = parse_optional_return_type(retSpecPosRef)

	if cstNode and retSpecPosRef then
		cstNode.returnSpecifierPosition = retSpecPosRef[1]
	end

	local funLocal: Syntax.AstLocal? = nil

	if localName then
		const bindingLocation = localNameLocation or start

		funLocal = push_local({
			name = { value = localName },
			location = bindingLocation,
			annotation = nil,
			colonPosition = nil,
			isConst = isConst == true,
		} :: Syntax.Binding)
	end

	const localsBegin = #LocalStack

	const fun = { Vararg = vararg, LoopDepth = 0 } :: Syntax.FunctionState

	table.insert(FunctionStack, fun)

	const selfLocal, vars = prepare_function_arguments(start, hasself, args)

	const body = parse_block()

	table.remove(FunctionStack)

	restore_locals(localsBegin)

	const endPosition = vector.create(TokenEndLine, TokenEndColumn)
	const hasEnd = expect_match_end_and_consume(
		ReservedEnd,
		matchFunctionType,
		matchFunctionLine,
		matchFunctionColumn
	)

	body.hasEnd = hasEnd

	const node = {
		kind = "ExprFunction",
		location = { begin = start.begin, end_ = endPosition },
		attributes = attributes,
		generics = generics,
		genericPacks = genericPacks,
		self = selfLocal,
		args = vars,
		vararg = vararg,
		varargLocation = varargLocation,
		body = body,
		functionDepth = #FunctionStack,
		debugname = debugname,
		returnAnnotation = typelist,
		varargAnnotation = varargAnnotation,
		argLocation = argLocation,
	} :: Syntax.AstExprFunction

	if StoreCstData and cstNode then
		cstNode.argsAnnotationColonPositions = extract_annotation_colon_positions(args)
		node.cstNode = cstNode
	end

	return node, funLocal
end

-- from Parser.cpp:parseFunctionStat
const function parse_function_stat(
	attributes: Syntax.Attrs,
	attributeStartLocation: Syntax.Location?,
	cstAttrLists: { Syntax.CstAttrList }?
): Syntax.AstStatFunction
	const startPosition = if attributeStartLocation
		then attributeStartLocation.begin
		else vector.create(TokenStartLine, TokenStartColumn)

	const matchFunctionType = TokenType
	const matchFunctionLine, matchFunctionColumn = TokenStartLine, TokenStartColumn
	const matchFunctionEndLine, matchFunctionEndColumn = TokenEndLine, TokenEndColumn

	next_lexeme()

	const parsedExpr, hasSelf, debugname = parse_function_name()
	const expr: Syntax.AstExpr = if is_expr_lvalue(parsedExpr) then parsedExpr else report_lvalue_error(parsedExpr)

	MatchRecoveryStopOnToken[ReservedEnd] += 1

	const body = parse_function_body(
		hasSelf,
		matchFunctionType,
		matchFunctionLine,
		matchFunctionColumn,
		matchFunctionEndLine,
		matchFunctionEndColumn,
		debugname,
		nil,
		nil,
		attributes,
		nil,
		false
	)

	MatchRecoveryStopOnToken[ReservedEnd] -= 1

	const node = {
		kind = "StatFunction",
		location = {
			begin = startPosition,
			end_ = body.location.end_,
		},
		name = expr,
		func = body,
	} :: Syntax.AstStatFunction

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatFunction",
			attrLists = cstAttrLists or {},
			functionKeywordPosition = vector.create(matchFunctionLine, matchFunctionColumn),
		}
	end

	return node
end

-- from Parser.cpp:validateAttribute
const function validate_attribute(
	loc: Syntax.Location,
	attributeName: string,
	attributes: Syntax.Attrs,
	args: { Syntax.AstExpr }
)
	const entry = kAttributeEntries[attributeName]
	local type_: string? = nil
	local argsValidator: ((Syntax.Location, { Syntax.AstExpr }) -> { Syntax.ParseError })? = nil

	if entry then
		type_ = entry.type
		argsValidator = entry.argsValidator
	elseif kDebugAttributeEntries[attributeName] then
		type_ = kDebugAttributeEntries[attributeName].type
	else
		if #attributeName == 0 then
			report(loc, "Attribute name is missing")
		else
			report(loc, "Invalid attribute '@%s'", attributeName)
		end
	end

	if type_ then
		for _, attr in attributes do
			if attr.type == type_ then
				report(loc, "Cannot duplicate attribute '@%s'", attributeName)
			end
		end

		if argsValidator then
			const validator = argsValidator :: (Syntax.Location, { Syntax.AstExpr }) -> { Syntax.ParseError }
			const errors = validator(loc, args)

			for _, err in errors do
				report(err.location, "%s", err.message)
			end
		end
	end

	return type_
end

-- from Parser.cpp:tableSeparator
const function table_separator(): number?
	if TokenType == Comma then
		return 0
	elseif TokenType == Semicolon then
		return 1
	else
		return nil
	end
end

-- from Parser.cpp:parseTableConstructor
const function cst_separator_position(separator: number?): Syntax.Position
	return if separator == nil then vector.create(0, 0) else vector.create(TokenStartLine, TokenStartColumn)
end

-- from Parser.cpp:parseTableConstructor
const function parse_table_constructor(): Syntax.AstExprTable
	const items = {} :: { Syntax.AstExprTableItem }
	const cstItems: { Syntax.CstExprTableItem }? = if StoreCstData then {} else nil

	const startLine, startColumn = TokenStartLine, TokenStartColumn

	const brace_type, brace_line, brace_col = TokenType, TokenStartLine, TokenStartColumn

	expect_and_consume(OpenBrace, "table literal")

	while TokenType ~= CloseBrace do
		local indexerOpenPos: Syntax.Position? = nil
		local indexerClosePos: Syntax.Position? = nil
		local equalsPos: Syntax.Position? = nil

		if TokenType == OpenBracket then
			if cstItems then
				indexerOpenPos = vector.create(TokenStartLine, TokenStartColumn)
			end

			const bracket_type, bracket_line, bracket_col = TokenType, TokenStartLine, TokenStartColumn

			next_lexeme()

			const key = Parser.parse_expr()

			if expect_match_and_consume(CloseBracket, bracket_type, bracket_line, bracket_col) then
				if cstItems then
					indexerClosePos = vector.create(PreviousStartLine, PreviousStartColumn)
				end
			end

			if expect_and_consume(Assign, "table field") then
				if cstItems then
					equalsPos = vector.create(PreviousStartLine, PreviousStartColumn)
				end
			end

			const value = Parser.parse_expr()

			table.insert(
				items,
				{
					kind = "General",
					key = key,
					value = value,
				} :: Syntax.AstExprTableItem
			)

			if cstItems then
				const separator = table_separator()

				table.insert(
					cstItems,
					{
						kind = "General",
						indexerOpenPosition = indexerOpenPos,
						indexerClosePosition = indexerClosePos,
						equalsPosition = equalsPos,
						separator = separator,
						separatorPosition = cst_separator_position(separator),
					} :: Syntax.CstExprTableItem
				)
			end
		elseif TokenType == Name and NextType == Assign then
			const name, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
				parse_name_scalars("table field")
			const fieldName = name :: string

			if expect_and_consume(Assign, "table field") then
				if cstItems then
					equalsPos = vector.create(PreviousStartLine, PreviousStartColumn)
				end
			end

			const key = {
				kind = "ExprConstantString",
				location = {
					begin = vector.create(nameStartLine, nameStartColumn),
					end_ = vector.create(nameEndLine, nameEndColumn),
				},
				value = fieldName,
				quoteStyle = QuoteStyle.Unquoted,
			}

			const value = Parser.parse_expr()

			if value.kind == "ExprFunction" then
				value.debugname = fieldName
			end

			table.insert(
				items,
				{
					kind = "Record",
					key = key,
					value = value,
				} :: Syntax.AstExprTableItem
			)

			if cstItems then
				const separator = table_separator()

				table.insert(
					cstItems,
					{
						kind = "Record",
						equalsPosition = equalsPos,
						separator = separator,
						separatorPosition = cst_separator_position(separator),
					} :: Syntax.CstExprTableItem
				)
			end
		else
			const expr = Parser.parse_expr()

			table.insert(
				items,
				{
					kind = "List",
					value = expr,
				} :: Syntax.AstExprTableItem
			)

			if cstItems then
				const separator = table_separator()

				table.insert(
					cstItems,
					{
						kind = "List",
						separator = separator,
						separatorPosition = cst_separator_position(separator),
					} :: Syntax.CstExprTableItem
				)
			end
		end

		if TokenType == Comma or TokenType == Semicolon then
			next_lexeme()
		elseif TokenType == OpenBracket or TokenType == Name then
			report(current_location(), "Expected ',' after table constructor element")
		elseif TokenType ~= CloseBrace then
			break
		end
	end

	local endLine, endColumn = TokenEndLine, TokenEndColumn

	if not expect_match_and_consume(CloseBrace, brace_type, brace_line, brace_col) then
		endLine, endColumn = PreviousEndLine, PreviousEndColumn
	end

	const node = {
		kind = "ExprTable",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		items = items,
	} :: Syntax.AstExprTable

	if cstItems then
		node.cstNode = {
			kind = "CstExprTable",
			items = cstItems,
		} :: Syntax.CstExprTable
	end

	return node
end

-- from Parser.cpp:extractStringDetails
const function extract_string_details()
	local style = 0
	local depth = 0

	if TokenType == QuotedString then
		style = TokenAux == 0 and CstQuotes.QuotedSingle or CstQuotes.QuotedDouble
	elseif TokenType == InterpStringSimple then
		style = CstQuotes.QuotedInterp
	elseif TokenType == RawString then
		style = CstQuotes.QuotedRaw
		depth = TokenAux or 0
	end

	return style, depth
end

-- from Parser.cpp:parseCharArray
const function parse_char_array(): string?
	const t = TokenType
	local data = TokenString or ""

	if t == QuotedString or t == InterpStringSimple then
		const ok, fixed = fixup_quoted_string(data)

		if not ok then
			next_lexeme()

			return nil
		end

		data = fixed :: string
	else
		data = fixup_multiline_string(data)
	end

	next_lexeme()

	return data
end

-- from Parser.cpp:parseString
const function parse_string(): Syntax.AstExprConstantString | Syntax.AstExprError
	const location = current_location()
	local quoteStyle = QuoteStyle.QuotedSimple

	if TokenType == RawString then
		quoteStyle = QuoteStyle.QuotedRaw
	end

	local fullStyle = 0
	local blockDepth = 0

	if StoreCstData then
		fullStyle, blockDepth = extract_string_details()
	end

	local originalString: string? = nil

	if StoreCstData then
		originalString = TokenString
	end

	const value = parse_char_array()
	if value then
		const node = {
			kind = "ExprConstantString",
			location = location,
			value = value,
			quoteStyle = quoteStyle,
		} :: Syntax.AstExprConstantString

		if StoreCstData then
			node.cstNode = {
				kind = "CstExprConstantString",
				sourceString = originalString,
				quoteStyle = fullStyle,
				blockDepth = blockDepth,
			}
		end

		return node :: Syntax.AstExprConstantString
	else
		return report_expr_error(location, {}, "String literal contains malformed escape sequence")
	end
end

-- from Parser.cpp:parseCallList
const function parse_call_list(commaPositions: { Syntax.Position }?): (
	{ Syntax.AstExpr },
	Syntax.Location,
	Syntax.Position?
)
	if TokenType == OpenParen then
		const argStart = vector.create(TokenEndLine, TokenEndColumn)
		const paren_type, paren_line, paren_col = TokenType, TokenStartLine, TokenStartColumn

		next_lexeme()

		const args: { Syntax.AstExpr } = {}

		if TokenType ~= CloseParen then
			parse_expr_list(args, commaPositions)
		end

		const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
		const endLine, endColumn = TokenEndLine, TokenEndColumn
		local closeParenPosition: Syntax.Position? = nil

		if expect_match_and_consume(CloseParen, paren_type, paren_line, paren_col) then
			if commaPositions then
				closeParenPosition = vector.create(endStartLine, endStartColumn)
			end
		end

		return args,
			{
				begin = argStart,
				end_ = vector.create(endLine, endColumn),
			},
			closeParenPosition
	elseif TokenType == OpenBrace then
		const argStart = vector.create(TokenEndLine, TokenEndColumn)
		const expr = parse_table_constructor()

		return { expr } :: { Syntax.AstExpr },
			{
				begin = argStart,
				end_ = vector.create(PreviousEndLine, PreviousEndColumn),
			},
			nil
	else
		const argLoc = current_location()
		const expr = parse_string()

		return { expr } :: { Syntax.AstExpr }, argLoc, nil
	end
end

-- from Parser.cpp:parseAttribute
const function parse_attribute(attributes: Syntax.Attrs): Syntax.CstAttrList?
	if TokenType == Attribute then
		const loc = current_location()
		const name = TokenString or ""
		const type_ = validate_attribute(loc, name, attributes, EmptyArray :: { Syntax.AstExpr })

		next_lexeme()

		const attr = {
			kind = "Attr",
			location = loc,
			type = type_ or "Unknown",
			args = EmptyArray :: { Syntax.AstExpr },
			name = name,
		} :: Syntax.AstAttr

		if StoreCstData then
			attr.cstNode = {
				kind = "CstAttr",
				hasAt = true,
			}
		end

		table.insert(attributes, attr)

		return nil
	else
		const open_type = TokenType
		const open_start_line, open_start_col = TokenStartLine, TokenStartColumn
		const commaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

		next_lexeme()

		if TokenType ~= CloseBracket then
			while true do
				const attrNameParsed, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
					parse_name_scalars("attribute name")

				const attrName = attrNameParsed or "%error-id%"

				const nameLoc = {
					begin = vector.create(nameStartLine, nameStartColumn),
					end_ = vector.create(nameEndLine, nameEndColumn),
				}
				local args: { Syntax.AstExpr } = {}
				local argsLocation = nameLoc
				local hasArgs = false
				local openParenLine, openParenColumn = 0, 0
				local closeParenLine, closeParenColumn = 0, 0
				const argsCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

				if TokenType == RawString or TokenType == QuotedString or TokenType == OpenBrace or TokenType == OpenParen then
					const argOpenType = TokenType

					if argOpenType == OpenParen then
						openParenLine, openParenColumn = TokenStartLine, TokenStartColumn
					end

					const args_, argsLoc_, parsedCloseParenPosition = parse_call_list(argsCommaPositions)

					args = args_
					argsLocation = argsLoc_
					hasArgs = true

					if argOpenType == OpenParen and parsedCloseParenPosition then
						closeParenLine = parsedCloseParenPosition.x
						closeParenColumn = parsedCloseParenPosition.y
					end

					for _, arg in args do
						if not ConstantLiteral[arg.kind] and not is_literal_table(arg) then
							report(argsLocation, "Only literals can be passed as arguments for attributes")
						end
					end
				end

				const type_ = validate_attribute(nameLoc, attrName, attributes, args)
				local attrLocation = nameLoc

				if hasArgs then
					attrLocation = {
						begin = nameLoc.begin,
						end_ = argsLocation.end_,
					}
				end

				const attr = {
					kind = "Attr",
					location = attrLocation,
					type = type_ or "Unknown",
					args = args,
					name = attrName,
				} :: Syntax.AstAttr

				if StoreCstData then
					attr.cstNode = if hasArgs
						then {
							kind = "CstParametrizedAttr",
							openParenPosition = vector.create(openParenLine, openParenColumn),
							closeParenPosition = vector.create(closeParenLine, closeParenColumn),
							argsCommaPositions = argsCommaPositions :: { Syntax.Position },
						}
						else {
							kind = "CstAttr",
							hasAt = false,
						}
				end

				table.insert(attributes, attr)

				if TokenType == Comma then
					if commaPositions then
						table.insert(commaPositions, vector.create(TokenStartLine, TokenStartColumn))
					end

					next_lexeme()
				else
					break
				end
			end
		else
			const errorLocation = {
				begin = vector.create(open_start_line, open_start_col),
				end_ = vector.create(TokenEndLine, TokenEndColumn),
			}

			report(errorLocation, "Attribute list cannot be empty")

			const attr = {
				kind = "Attr",
				location = errorLocation,
				type = "Unknown",
				args = EmptyArray :: { Syntax.AstExpr },
				name = "%error-id%",
			} :: Syntax.AstAttr

			if StoreCstData then
				attr.cstNode = {
					kind = "CstAttr",
					hasAt = false,
				}
			end

			table.insert(attributes, attr)
		end

		const closeBracketLine = if TokenType == CloseBracket then TokenStartLine else 0
		const closeBracketColumn = if TokenType == CloseBracket then TokenStartColumn else 0

		expect_match_and_consume(CloseBracket, open_type, open_start_line, open_start_col)

		const cstList: Syntax.CstAttrList? = if StoreCstData
			then {
				kind = "CstAttrList",
				atBracketPosition = vector.create(open_start_line, open_start_col),
				closeBracketPosition = vector.create(closeBracketLine, closeBracketColumn),
				commaPositions = commaPositions :: { Syntax.Position },
			}
			else nil

		return cstList
	end
end

-- from Parser.cpp:getAttributeStartLocation
const function get_attribute_start_location(
	attributes: Syntax.Attrs,
	cstAttrLists: { Syntax.CstAttrList }?
): Syntax.Location
	const firstAttrLocation = attributes[1].location

	if cstAttrLists and #cstAttrLists > 0 then
		const atBracketPosition = cstAttrLists[1].atBracketPosition
		const firstBegin = firstAttrLocation.begin

		if
			firstBegin.x < atBracketPosition.x
			or (firstBegin.x == atBracketPosition.x and firstBegin.y < atBracketPosition.y)
		then
			return firstAttrLocation
		end

		return { begin = atBracketPosition, end_ = atBracketPosition }
	end

	return firstAttrLocation
end

-- from Parser.cpp:parseAttributes
const function parse_attributes(): (Syntax.Attrs, Syntax.Location, { Syntax.CstAttrList }?)
	const attributes: Syntax.Attrs = {}
	const cstAttrLists: { Syntax.CstAttrList }? = if StoreCstData then {} else nil

	while TokenType == Attribute or TokenType == AttributeOpen do
		const cstAttrList = parse_attribute(attributes)

		if cstAttrLists and cstAttrList then
			table.insert(cstAttrLists, cstAttrList)
		end
	end

	return attributes, get_attribute_start_location(attributes, cstAttrLists), cstAttrLists
end

-- from Parser.cpp:isEnoughValues
const function is_enough_values(values: { Syntax.AstExpr }, expected: number): boolean
	if #values > 0 then
		const last = values[#values]

		if last.kind == "ExprCall" or last.kind == "ExprVarargs" then
			return true
		end
	end

	return #values == expected
end

-- from Parser.cpp:parseIndexName
const function parse_index_name(context: string?, prev: Syntax.Position): (string?, number, number, number, number)
	if TokenType == Name then
		return parse_name_scalars(context)
	end

	report_name_error(context)

	if TokenType >= ReservedAnd and TokenType < ReservedLimit and TokenStartLine == prev.x then
		const name = ReversedKeywords[TokenType]
		const startLine, startColumn = TokenStartLine, TokenStartColumn
		const endLine, endColumn = TokenEndLine, TokenEndColumn

		next_lexeme()

		return name, startLine, startColumn, endLine, endColumn
	end

	return "%error-id%", TokenStartLine, TokenStartColumn, TokenStartLine, TokenStartColumn
end

-- from Parser.cpp:parseClassRefExpr
const function parse_class_ref_expr(): Syntax.AstExpr
	const start = current_location().begin
	const name = parse_name_expr("class reference expression")

	if TokenType == Dot then
		next_lexeme()

		const index, indexStartLine, indexStartColumn, indexEndLine, indexEndColumn =
			parse_index_name("class reference expression", vector.create(TokenStartLine, TokenStartColumn))
		const opPosition = vector.create(TokenStartLine, TokenStartColumn)
		const indexName = index or "%error-id%"

		return {
			kind = "ExprIndexName",
			location = {
				begin = start,
				end_ = vector.create(indexEndLine, indexEndColumn),
			},
			expr = name,
			index = indexName,
			indexLocation = {
				begin = vector.create(indexStartLine, indexStartColumn),
				end_ = vector.create(indexEndLine, indexEndColumn),
			},
			opPosition = opPosition,
			op = 46,
			privateAccess = InClassMethodBody and is_private_field_name(indexName),
		} :: Syntax.AstExprIndexName
	elseif TokenType == OpenBracket then
		next_lexeme()

		const key = Parser.parse_expr()
		local endPosition = key.location.end_

		if expect_and_consume(CloseBracket, "class reference expression") then
			endPosition = vector.create(PreviousEndLine, PreviousEndColumn)
		end

		return {
			kind = "ExprIndexExpr",
			location = { begin = start, end_ = endPosition },
			expr = name,
			index = key,
		} :: Syntax.AstExprIndexExpr
	end

	return name
end

-- from Parser.cpp:atClassKeyword
const function at_class_keyword(): boolean
	if TokenType ~= Name then
		return false
	end

	if TokenString == "class" then
		return NextType == Name
	end

	if TokenString == "open" then
		return NextType == Name and NextString == "class"
	end

	return false
end

-- from Parser.cpp:parseClassStat
const function parse_class_stat(
	start: Syntax.Location,
	declModifier: Syntax.AstStatClassDeclModifier,
	open: boolean
): Syntax.AstStatClass | Syntax.AstStatError
	local name = parse_name_opt("class name")

	if not name then
		name = {
			name = { value = "%error-id%" },
			location = current_location(),
		} :: Syntax.Binding
	end

	const className = name :: Syntax.Binding
	local superExpr: Syntax.AstExpr? = nil

	if TokenType == Name and TokenString == "extends" then
		next_lexeme()
		superExpr = parse_class_ref_expr()
	end

	local nameLocal: Syntax.AstLocal? = nil
	local nameExpr: Syntax.AstExpr? = nil

	if declModifier == "None" then
		const existing = LocalMap[className.name.value]
		if existing then
			if existing.functionDepth < TypeFunctionDepth then
				return report_stat_error(
					current_location(),
					{},
					{},
					"Type function cannot assign to outer local '%s'",
					existing.name
				)
			end

			nameExpr = {
				kind = "ExprLocal",
				location = className.location,
				["local"] = existing,
				upvalue = existing.functionDepth ~= #FunctionStack - 1,
			} :: Syntax.AstExprLocal
		else
			nameExpr = {
				kind = "ExprGlobal",
				location = className.location,
				name = className.name.value,
			} :: Syntax.AstExprGlobal
		end

		if not is_expr_lvalue(nameExpr :: Syntax.AstExpr) then
			nameExpr = report_lvalue_error(nameExpr :: Syntax.AstExpr)
		end
	else
		nameLocal = push_local({
			name = className.name,
			location = className.location,
			isConst = declModifier == "Const" or declModifier == "Export",
		} :: Syntax.Binding)
	end

	const members = {} :: { Syntax.AstClassMember }
	const memberNames: { [string]: boolean } = {}
	local privateFieldCount = 0
	local privateMethodCount = 0

	while TokenType ~= ReservedEnd and TokenType ~= Eof do
		local access: Syntax.AstClassAccess? = nil
		local qualifierLocation = nil :: Syntax.Location?

		if TokenType == Name then
			if TokenString == "public" then
				access = "Public" :: Syntax.AstClassAccess
				qualifierLocation = current_location()
				next_lexeme()
			elseif TokenString == "private" then
				access = "Private" :: Syntax.AstClassAccess
				qualifierLocation = current_location()
				next_lexeme()
			end
		end

		if access and TokenType ~= ReservedFunction then
			const propName = parse_name_opt("class property name")

			if not propName then
				continue
			end

			local propType = nil :: Syntax.AstType?
			local typeColonLocation = nil :: Syntax.Location?

			if TokenType == Colon then
				typeColonLocation = current_location()
				next_lexeme()
				propType = parse_type()
			end

			const nameError = get_class_field_name_error(propName.name.value, access)
			if nameError then
				report(propName.location, "%s", nameError)
			elseif string.sub(propName.name.value, 1, 2) == "__" then
				report(propName.location, "Class properties cannot start with '__'")
			elseif memberNames[propName.name.value] then
				report(propName.location, "Duplicate class member '%s'", propName.name.value)
			else
				memberNames[propName.name.value] = true

				if access == "Private" then
					privateFieldCount += 1
				end

				table.insert(
					members,
					{
						kind = "ClassProperty",
						qualifierLocation = qualifierLocation,
						name = propName.name,
						nameLocation = propName.location,
						typeColonLocation = typeColonLocation,
						type = propType,
						access = access,
					} :: Syntax.AstClassProperty
				)
			end
		elseif TokenType == ReservedFunction then
			const methodAccess = access or "Public"
			const matchFunctionType = TokenType
			const matchFunctionLine, matchFunctionColumn = TokenStartLine, TokenStartColumn
			const matchFunctionEndLine, matchFunctionEndColumn = TokenEndLine, TokenEndColumn

			next_lexeme()

			const methodNameParsed, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
				parse_name_scalars("method name")


			const methodName = methodNameParsed or "%error-id%"

			const methodNameLocation = {
				begin = vector.create(nameStartLine, nameStartColumn),
				end_ = vector.create(nameEndLine, nameEndColumn),
			}

			MatchRecoveryStopOnToken[ReservedEnd] += 1

			const oldInClassMethodBody = InClassMethodBody

			InClassMethodBody = true

			const body = parse_function_body(
				false,
				matchFunctionType,
				matchFunctionLine,
				matchFunctionColumn,
				matchFunctionEndLine,
				matchFunctionEndColumn,
				methodName,
				nil,
				nil,
				EmptyArray :: Syntax.Attrs,
				nil,
				false
			)

			InClassMethodBody = oldInClassMethodBody

			MatchRecoveryStopOnToken[ReservedEnd] -= 1

			const selfAnnotation = if #body.args > 0 and body.args[1].name == "self" then body.args[1].annotation else nil

			if selfAnnotation then
				report(selfAnnotation.location, "The 'self' parameter cannot have a type annotation")
			end

			const nameError = get_class_field_name_error(methodName, methodAccess)
			if nameError then
				report(methodNameLocation, "%s", nameError)
			elseif string.sub(methodName, 1, 2) == "__" then
				if DisallowedClassMetamethods[methodName] then
					report(methodNameLocation, "Classes cannot define '%s' as a metamethod", methodName)
				elseif not AllowedClassMetamethods[methodName] then
					report(
						methodNameLocation,
						"Cannot use '%s' as a method name: names starting with '__' are reserved",
						methodName
					)
				end
			end

			if memberNames[methodName] then
				report(methodNameLocation, "Duplicate class member '%s'", methodName)
			else
				memberNames[methodName] = true

				if methodAccess == "Private" then
					privateMethodCount += 1
				end

				table.insert(
					members,
					{
						kind = "ClassMethod",
						qualifierLocation = qualifierLocation,
						keywordLocation = {
							begin = vector.create(matchFunctionLine, matchFunctionColumn),
							end_ = vector.create(matchFunctionEndLine, matchFunctionEndColumn),
						},
						functionName = { value = methodName },
						nameLocation = methodNameLocation,
						func = body,
						access = methodAccess,
					} :: Syntax.AstClassMethod
				)
			end
		else
			report(current_location(), "Only class properties and functions can be declared within a class")
			next_lexeme()
		end
	end

	if privateFieldCount > kMaxClassPrivateProperties then
		report(
			className.location,
			"Exceeded the maximum of %d private fields in a class",
			kMaxClassPrivateProperties
		)
	end

	if privateMethodCount > kMaxClassPrivateProperties then
		report(
			className.location,
			"Exceeded the maximum of %d private methods in a class",
			kMaxClassPrivateProperties
		)
	end

	const endLine, endColumn = TokenEndLine, TokenEndColumn

	expect_and_consume(ReservedEnd, "class")

	return {
		kind = "StatClass",
		location = {
			begin = start.begin,
			end_ = vector.create(endLine, endColumn),
		},
		exprName = nameExpr,
		localName = nameLocal,
		super = superExpr,
		members = members,
		declModifier = declModifier,
		open = open,
	} :: Syntax.AstStatClass
end

-- from Parser.cpp:parseLocal
const function parse_local(
	start: Syntax.Location,
	keywordPosition: Syntax.Position,
	attributes: Syntax.Attrs?,
	cstAttrLists: { Syntax.CstAttrList }?,
	isConst: boolean
): Syntax.AstStatLocal | Syntax.AstStatLocalFunction | Syntax.AstStatClass | Syntax.AstStatError
	if not isConst then
		next_lexeme()
	end

	if UserDefinedClasses and at_class_keyword() then
		const open = TokenString == "open"

		if open then
			next_lexeme()
		end

		next_lexeme()

		if attributes and #attributes ~= 0 then
			report(start, "Attributes are not supported on class declarations")
		end

		return parse_class_stat(start, if isConst then "Const" else "Local", open)
	end

	if TokenType == ReservedFunction then
		const matchFunctionType = TokenType
		const matchFunctionLine = TokenStartLine
		local matchFunctionColumn = TokenStartColumn
		const matchFunctionEndLine, matchFunctionEndColumn = TokenEndLine, TokenEndColumn

		next_lexeme()

		if matchFunctionLine == start.begin.x then
			matchFunctionColumn = start.begin.y
		end

		const nameParsed, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
			parse_name_scalars("variable name")


		const name = nameParsed or "%error-id%"

		const nameLocation = {
			begin = vector.create(nameStartLine, nameStartColumn),
			end_ = vector.create(nameEndLine, nameEndColumn),
		}

		MatchRecoveryStopOnToken[ReservedEnd] += 1

		const body, var = parse_function_body(
			false,
			matchFunctionType,
			matchFunctionLine,
			matchFunctionColumn,
			matchFunctionEndLine,
			matchFunctionEndColumn,
			name,
			name,
			nameLocation,
			attributes or (EmptyArray :: Syntax.Attrs),
			nil,
			isConst
		)

		MatchRecoveryStopOnToken[ReservedEnd] -= 1

		const node = {
			kind = "StatLocalFunction",
			location = { begin = start.begin, end_ = body.location.end_ },
			name = var,
			func = body,
			isConst = isConst,
			constKeywordBegin = if isConst then keywordPosition else nil,
		} :: Syntax.AstStatLocalFunction

		if StoreCstData then
			node.cstNode = {
				kind = "CstStatLocalFunction",
				attrLists = cstAttrLists or {},
				localKeywordPosition = keywordPosition,
				functionKeywordPosition = vector.create(matchFunctionLine, matchFunctionColumn),
			}
		end

		return node
	else
		if attributes and #attributes ~= 0 then
			return report_stat_error(
				current_location(),
				{},
				{},
				"Expected 'function' after local declaration with attribute, but got %s instead",
				lexeme_to_string(TokenType, TokenString, TokenCodepoint)
			)
		end

		MatchRecoveryStopOnToken[Assign] += 1

		const names: { Syntax.Binding } = {}
		const varsCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

		parse_binding_list(names, false, varsCommaPositions, nil, nil, isConst)

		MatchRecoveryStopOnToken[Assign] -= 1

		const vars: { Syntax.AstLocal } = {}
		const values: { Syntax.AstExpr } = {}
		const valuesCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil
		local equalsSignLocation: Syntax.Location? = nil

		if TokenType == Assign then
			equalsSignLocation = current_location()
			next_lexeme()
			parse_expr_list(values, valuesCommaPositions)
		end

		for _, binding in names do
			table.insert(vars, push_local(binding))
		end

		local end_

		if #values == 0 then
			end_ = vector.create(PreviousEndLine, PreviousEndColumn)
		else
			end_ = values[#values].location.end_
		end

		if isConst and not is_enough_values(values, #vars) then
			report({ begin = start.begin, end_ = end_ }, "Missing initializer in const declaration")
		end

		const node = {
			kind = "StatLocal",
			location = { begin = start.begin, end_ = end_ },
			vars = vars,
			values = values,
			equalsSignLocation = equalsSignLocation,
			isConst = isConst,
			isExported = false,
		} :: Syntax.AstStatLocal

		if varsCommaPositions and valuesCommaPositions then
			node.cstNode = {
				kind = "CstStatLocal",
				varsAnnotationColonPositions = extract_annotation_colon_positions(names),
				varsCommaPositions = varsCommaPositions,
				valuesCommaPositions = valuesCommaPositions,
			}
		end

		return node
	end
end

-- from Parser.cpp:parseExportValue
const function check_duplicate_export(name: string, location: Syntax.Location): boolean
	if DeclaredExportBindings[name] then
		return false
	end

	if DeclaredExportBindings == EmptyArray then
		DeclaredExportBindings = {}
	end

	DeclaredExportBindings[name] = location

	return true
end

-- from Parser.cpp:parseExportValue
const function export_local_stat(stat: Syntax.AstStat, keywordLocation: Syntax.Location): Syntax.AstStat
	if stat.kind == "StatLocal" then
		stat.isExported = true

		for _, local_ in stat.vars do
			if not check_duplicate_export(local_.name, local_.location) then
				report(local_.location, "Duplicate exported identifier '%s'", local_.name)
			else
				local_.isExported = true
			end
		end

		stat.keywordLocation = keywordLocation
	end

	return stat
end

-- from Parser.cpp:parseExportValue
const function parse_export_value(
	start: Syntax.Location,
	keywordPosition: Syntax.Position,
	attributes: Syntax.Attrs,
	cstAttrLists: { Syntax.CstAttrList }?
): Syntax.AstStat
	if #FunctionStack ~= 1 or RecursionCounter ~= 1 then
		report(start, "'export' may only be applied to top-level statements")
	end

	if HasModuleReturn then
		report(start, "Exporting values is not compatible with top-level return (export/return conflict)")
	end

	if #attributes ~= 0 and TokenType ~= ReservedFunction then
		report(
			current_location(),
			"Expected 'function' after export declaration with attribute, but got %s instead",
			lexeme_to_string(TokenType, TokenString, TokenCodepoint)
		)
	end

	if TokenType == ReservedLocal then
		const localKeywordLocation = current_location()

		if NextType == ReservedFunction then
			report(
				start,
				if UserDefinedClasses
					then "'export' must be followed by an identifier, 'function', or a class declaration; try removing 'local'"
					else "'export' must be followed by an identifier or 'function'; try removing 'local'"
			)

			return parse_local(start, localKeywordLocation.begin, nil, nil, true)
		elseif UserDefinedClasses and NextType == Name and NextString == "class" then
			report(
				start,
				"'export' must be followed by an identifier, 'function', or a class declaration; try removing 'local'"
			)

			return parse_local(start, localKeywordLocation.begin, nil, nil, true)
		end

		return export_local_stat(parse_local(start, keywordPosition, nil, nil, false), localKeywordLocation)
	elseif TokenType == ReservedFunction then
		const stat = parse_local(start, keywordPosition, attributes, cstAttrLists, true)

		if stat.kind == "StatLocalFunction" and stat.name then
			if not check_duplicate_export(stat.name.name, stat.name.location) then
				report(stat.name.location, "Duplicate exported identifier '%s'", stat.name.name)
			end

			stat.name.isExported = true
			stat.name.isConst = true
		end

		return stat
	elseif TokenType == Name and TokenString == "const" then
		const constKeywordLocation = current_location()

		next_lexeme()

		if UserDefinedClasses and at_class_keyword() then
			report(
				start,
				"'export' must be followed by an identifier, 'function', or a class declaration; try removing 'const'"
			)

			return parse_local(start, constKeywordLocation.begin, nil, nil, true)
		elseif TokenType == ReservedFunction then
			report(
				start,
				if UserDefinedClasses
					then "'export' must be followed by an identifier, 'function', or a class declaration; try removing 'const'"
					else "'export' must be followed by an identifier or 'function'"
			)

			return parse_local(start, constKeywordLocation.begin, nil, nil, true)
		end

		return export_local_stat(parse_local(start, constKeywordLocation.begin, nil, nil, true), constKeywordLocation)
	elseif UserDefinedClasses and at_class_keyword() then
		const open = TokenString == "open"

		next_lexeme()

		if open then
			if TokenType ~= Name or TokenString ~= "class" then
				return report_stat_error(start, {}, {}, "Incomplete statement: expected a class definition after 'open'")
			end

			next_lexeme()
		end

		const stat = parse_class_stat(start, "Export", open)

		if stat.kind == "StatClass" then
			const classLocal = stat.localName :: Syntax.AstLocal

			if not check_duplicate_export(classLocal.name, classLocal.location) then
				report(classLocal.location, "Duplicate exported identifier '%s'", classLocal.name)
			end

			classLocal.isExported = true
		end

		return stat
	end

	return report_stat_error(
		start,
		{},
		{},
		if UserDefinedClasses
			then "'export' must be followed by an identifier, 'function', or a class declaration"
			else "'export' must be followed by an identifier or 'function'"
	)
end

-- from Parser.cpp:parsePrefixExpr
const function parse_prefix_expr(): Syntax.AstExpr
	if TokenType == OpenParen then
		const start = vector.create(TokenStartLine, TokenStartColumn)
		const Paren_type = TokenType
		const Paren_line = TokenStartLine
		const Paren_col = TokenStartColumn

		next_lexeme()

		const expr = Parser.parse_expr()

		local end_ = vector.create(TokenEndLine, TokenEndColumn)
		local closeLine, closeColumn = 0, 0

		if TokenType ~= CloseParen then
			expect_match_and_consume_fail(

				CloseParen,
				Paren_type,
				Paren_line,
				Paren_col,
				TokenType == Assign and "; did you mean to use '{' when defining a table?" or nil
			)

			end_ = vector.create(PreviousEndLine, PreviousEndColumn)
		else
			closeLine, closeColumn = TokenStartLine, TokenStartColumn
			next_lexeme()
		end

		const node = {
			kind = "ExprGroup",
			location = {
				begin = start,
				end_ = end_,
			},
			expr = expr,
		} :: Syntax.AstExprGroup

		if StoreCstData then
			node.cstNode = {
				kind = "CstExprGroup",
				closePosition = vector.create(closeLine, closeColumn),
			}
		end

		return node
	else
		return parse_name_expr("expression")
	end
end

-- from Parser.cpp:parseTypeParams
const function parse_type_params(
	openingPosRef: { Syntax.Position }?,
	commaPosRef: { Syntax.Position }?,
	closingPosRef: { Syntax.Position }?
): { Syntax.AstTypeOrPack }
	const params = {} :: { Syntax.AstTypeOrPack }

	if TokenType == Less then
		const beginType = TokenType
		const beginLine, beginColumn = TokenStartLine, TokenStartColumn

		if openingPosRef then
			openingPosRef[1] = vector.create(beginLine, beginColumn)
		end

		next_lexeme()

		while true do
			if should_parse_type_pack() then
				const pack = parse_type_pack()

				table.insert(params, { typePack = pack, type = nil })
			elseif TokenType == OpenParen then
				const beginParenLine, beginParenColumn = TokenStartLine, TokenStartColumn
				local type_: Syntax.AstType? = nil
				local typePack: Syntax.AstTypePack? = nil
				const t = TokenType

				if t ~= Pipe and t ~= Ampersand then
					type_, typePack = Parser.parse_simple_type(true, false)
				end

				if typePack then
					if
						typePack.kind == "TypePackExplicit"
						and #typePack.types == 1
						and not typePack.tailType
						and (TokenType == Pipe or TokenType == Question or TokenType == Ampersand)
					then
						const parenTy = typePack.types[1]

						const node = {
							kind = "TypeGroup",
							location = {
								begin = vector.create(beginParenLine, beginParenColumn),
								end_ = vector.create(PreviousEndLine, PreviousEndColumn),
							},
							type = parenTy,
						} :: Syntax.AstTypeGroup

						if StoreCstData then
							local closePosition = parenTy.location.end_

							if typePack.cstNode and typePack.cstNode.closeParenthesesPosition then
								closePosition = typePack.cstNode.closeParenthesesPosition
							end

							node.cstNode = {
								kind = "CstTypeGroup",
								closePosition = closePosition,
							}
						end

						table.insert(
							params,
							{ type = parse_type_suffix(node, beginParenLine, beginParenColumn), typePack = nil }
						)
					else
						table.insert(params, { type = nil, typePack = typePack })
					end
				else
					table.insert(
						params,
						{ type = parse_type_suffix(type_, beginParenLine, beginParenColumn), typePack = nil }
					)
				end
			elseif TokenType == Greater and #params == 0 then
				break
			else
				table.insert(params, { type = parse_type(false), typePack = nil })
			end

			if TokenType == Comma then
				if commaPosRef then
					table.insert(commaPosRef, vector.create(TokenStartLine, TokenStartColumn))
				end

				next_lexeme()
			else
				break
			end
		end

		if expect_match_and_consume(Greater, beginType, beginLine, beginColumn, false) and closingPosRef then
			closingPosRef[1] = vector.create(PreviousStartLine, PreviousStartColumn)
		end
	end

	return params
end

-- from Parser.cpp:parseTypeInstantiationExpr
const function parse_type_instantiation_expr(): ({ Syntax.AstTypeOrPack }, Syntax.CstTypeInstantiation?, Syntax.Position)
	const begin_type, begin_line, begin_col = TokenType, TokenStartLine, TokenStartColumn
	const leftArrow1 = if StoreCstData then vector.create(TokenStartLine, TokenStartColumn) else nil

	next_lexeme()

	const leftArrow2Ref: { Syntax.Position }? = if StoreCstData then {} else nil
	const commaPositions: { Syntax.Position }? = if StoreCstData then {} else nil
	const rightArrow1Ref: { Syntax.Position }? = if StoreCstData then {} else nil

	const typesOrPacks = parse_type_params(leftArrow2Ref, commaPositions, rightArrow1Ref)

	const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
	const endPosition = vector.create(TokenEndLine, TokenEndColumn)
	const rightArrow2 = if StoreCstData
		then if TokenType == Greater
			then vector.create(endStartLine, endStartColumn)
			else vector.create(0, 0)
		else nil

	expect_match_and_consume(Greater, begin_type, begin_line, begin_col)

	local cstData: Syntax.CstTypeInstantiation? = nil

	if leftArrow1 and leftArrow2Ref and commaPositions and rightArrow1Ref and rightArrow2 then
		cstData = {
			kind = "CstTypeInstantiation",
			leftArrow1Position = leftArrow1,
			leftArrow2Position = leftArrow2Ref[1],
			commaPositions = commaPositions,
			rightArrow1Position = rightArrow1Ref[1],
			rightArrow2Position = rightArrow2,
		}
	end

	if cstData then
		return typesOrPacks, cstData :: Syntax.CstTypeInstantiation, endPosition
	end

	return typesOrPacks, nil, endPosition
end

-- from Parser.cpp:reportAmbiguousCallError
const function report_ambiguous_call_error()
	report(
		current_location(),
		"Ambiguous syntax: this looks like an argument list for a function call, but could also be a start of new statement; use ';' to separate statements"
	)
end

-- from Parser.cpp:reportFunctionArgsError
const function report_function_args_error(func: Syntax.AstExpr, selfCall: boolean): Syntax.AstExpr
	if selfCall and TokenStartLine ~= func.location.end_.x then
		return report_expr_error(func.location :: Syntax.Location, { func }, "Expected function call arguments after '('")
	else
		return report_expr_error(
			{
				begin = func.location.begin,
				end_ = vector.create(TokenStartLine, TokenStartColumn),
			},
			{ func },
			"Expected '(', '{' or <string> when parsing function call, got %s",
			lexeme_to_string(TokenType, TokenString, TokenCodepoint)
		)
	end
end

-- from Parser.cpp:parseFunctionArgs
const function parse_function_args(func: Syntax.AstExpr, selfCall: boolean): Syntax.AstExpr
	if TokenType == OpenParen then
		const argStart = vector.create(TokenEndLine, TokenEndColumn)

		if func.location.end_.x ~= TokenStartLine then
			report_ambiguous_call_error()
		end

		const paren_type, paren_line, paren_col = TokenType, TokenStartLine, TokenStartColumn

		next_lexeme()

		local args = EmptyArray :: { Syntax.AstExpr }
		const commaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

		if TokenType ~= CloseParen then
			args = {}
			parse_expr_list(args, commaPositions)
		end

		const endLine, endColumn = TokenEndLine, TokenEndColumn
		local closeParen: Syntax.Position? = if StoreCstData then vector.create(0, 0) else nil

		if expect_match_and_consume(CloseParen, paren_type, paren_line, paren_col) then
			if closeParen then
				closeParen = vector.create(PreviousStartLine, PreviousStartColumn)
			end
		end

		const endPosition = vector.create(endLine, endColumn)
		const result = {
			kind = "ExprCall",
			location = { begin = func.location.begin, end_ = endPosition },
			func = func,
			args = args,
			self = selfCall,
			typeArguments = EmptyArray :: { Syntax.AstTypeOrPack },
			argLocation = { begin = argStart, end_ = endPosition },
			tableCall = false,
		} :: Syntax.AstExprCall

		if commaPositions and closeParen then
			result.cstNode = {
				kind = "CstExprCall",
				openParens = vector.create(paren_line, paren_col),
				closeParens = closeParen,
				commaPositions = commaPositions,
				explicitTypes = nil,
			}
		end

		return result
	elseif TokenType == OpenBrace then
		const argStart = vector.create(TokenEndLine, TokenEndColumn)
		const expr = parse_table_constructor()
		const argEnd = vector.create(PreviousEndLine, PreviousEndColumn)

		const result = {
			kind = "ExprCall",
			location = {
				begin = func.location.begin,
				end_ = expr.location.end_,
			},
			func = func,
			args = { expr },
			self = selfCall,
			typeArguments = EmptyArray :: { Syntax.AstTypeOrPack },
			argLocation = {
				begin = argStart,
				end_ = argEnd,
			},
			tableCall = true,
		} :: Syntax.AstExprCall

		if StoreCstData then
			result.cstNode = {
				kind = "CstExprCall",
				commaPositions = {},
				explicitTypes = nil,
			}
		end

		return result
	elseif TokenType == RawString or TokenType == QuotedString then
		const argLocation = current_location()
		const expr = parse_string()

		const result = {
			kind = "ExprCall",
			location = {
				begin = func.location.begin,
				end_ = expr.location.end_,
			},
			func = func,
			args = { expr },
			self = selfCall,
			typeArguments = EmptyArray :: { Syntax.AstTypeOrPack },
			argLocation = argLocation,
			tableCall = false,
		} :: Syntax.AstExprCall

		if StoreCstData then
			result.cstNode = {
				kind = "CstExprCall",
				commaPositions = {},
				explicitTypes = nil,
			}
		end

		return result
	else
		return report_function_args_error(func, selfCall)
	end
end

-- from Parser.cpp:parseExplicitTypeInstantiationExpr
const function parse_explicit_type_instantiation_expr(
	start: Syntax.Position,
	basedOnExpr: Syntax.AstExpr
): Syntax.AstExprInstantiate
	const typesOrPacks, cstInstantiation, endPosition = parse_type_instantiation_expr()

	const expr = {
		kind = "ExprInstantiate",
		location = { begin = start, end_ = endPosition },
		expr = basedOnExpr,
		typeArguments = typesOrPacks,
	} :: Syntax.AstExprInstantiate

	if cstInstantiation then
		expr.cstNode = {
			kind = "CstExprExplicitTypeInstantiation",
			instantiation = cstInstantiation,
		}
	end

	return expr
end

-- from Parser.cpp:parsePrimaryExpr
const function parse_primary_expr(asStatement: boolean): Syntax.AstExpr
	local expr: Syntax.AstExpr = parse_prefix_expr()

	const oldRecursion = RecursionCounter

	while true do
		if TokenType == Dot then
			const opPosition = vector.create(TokenStartLine, TokenStartColumn)

			next_lexeme()

			const index, indexStartLine, indexStartColumn, indexEndLine, indexEndColumn =
				parse_index_name(nil, opPosition)
			const indexLocation = {
				begin = vector.create(indexStartLine, indexStartColumn),
				end_ = vector.create(indexEndLine, indexEndColumn),
			}

			expr = {
				kind = "ExprIndexName",
				location = { begin = expr.location.begin, end_ = indexLocation.end_ },
				expr = expr,
				index = index,
				indexLocation = indexLocation,
				opPosition = opPosition,
				op = 46,
				privateAccess = InClassMethodBody and is_private_field_name(index :: string),
			} :: Syntax.AstExprIndexName
		elseif TokenType == OpenBracket then
			const bracket_type, bracket_line, bracket_col = TokenType, TokenStartLine, TokenStartColumn

			next_lexeme()

			const index = Parser.parse_expr()
			const end_ = vector.create(TokenEndLine, TokenEndColumn)
			local closeBracketLine, closeBracketColumn = 0, 0

			if expect_match_and_consume(CloseBracket, bracket_type, bracket_line, bracket_col) then
				closeBracketLine, closeBracketColumn = PreviousStartLine, PreviousStartColumn
			end

			expr = {
				kind = "ExprIndexExpr",
				location = { begin = expr.location.begin, end_ = end_ },
				expr = expr,
				index = index,
			} :: Syntax.AstExprIndexExpr

			if StoreCstData then
				expr.cstNode = {
					kind = "CstExprIndexExpr",
					openBracketPosition = vector.create(bracket_line, bracket_col),
					closeBracketPosition = vector.create(closeBracketLine, closeBracketColumn),
				}
			end
		elseif TokenType == Colon then
			const opPosition = vector.create(TokenStartLine, TokenStartColumn)

			next_lexeme()

			const index, indexStartLine, indexStartColumn, indexEndLine, indexEndColumn =
				parse_index_name("method name", opPosition)
			const indexLocation = {
				begin = vector.create(indexStartLine, indexStartColumn),
				end_ = vector.create(indexEndLine, indexEndColumn),
			}

			const func = {
				kind = "ExprIndexName",
				location = { begin = expr.location.begin, end_ = indexLocation.end_ },
				expr = expr,
				index = index,
				indexLocation = indexLocation,
				opPosition = opPosition,
				op = 58,
				privateAccess = InClassMethodBody and is_private_field_name(index :: string),
			} :: Syntax.AstExprIndexName

			local typeArgs: { Syntax.AstTypeOrPack } = {}
			local cstInstantiation: Syntax.CstTypeInstantiation? = nil

			if TokenType == Less and NextType == Less then
				typeArgs, cstInstantiation = parse_type_instantiation_expr()
			end

			const callExpr = parse_function_args(func, true)

			expr = callExpr

			if #typeArgs > 0 and callExpr.kind == "ExprCall" then
				callExpr.typeArguments = typeArgs
			end

			if StoreCstData and cstInstantiation and (callExpr :: Syntax.AstExprCall).cstNode then
				(callExpr.cstNode :: Syntax.CstExprCall).explicitTypes = cstInstantiation
			end
		elseif TokenType == OpenParen then
			if not asStatement and expr.location.end_.x ~= TokenStartLine then
				report_ambiguous_call_error()

				break
			end

			expr = parse_function_args(expr, false)
		elseif TokenType == OpenBrace or TokenType == RawString or TokenType == QuotedString then
			expr = parse_function_args(expr, false)
		elseif TokenType == Less and NextType == Less then
			expr = parse_explicit_type_instantiation_expr(expr.location.begin, expr)
		else
			break
		end

		increment_recursion_counter("expression")
	end

	RecursionCounter = oldRecursion

	return expr
end

-- from Parser.cpp:parseReturnType
const function empty_return_type_pack(location: Syntax.Location): Syntax.AstTypePackExplicit
	return {
		kind = "TypePackExplicit",
		location = location,
		types = EmptyArray :: { Syntax.AstType },
		tailType = nil,
	} :: Syntax.AstTypePackExplicit
end

-- from Parser.cpp:parseDeclaredExternTypeMethod
const function parse_declared_extern_type_method(attributes: Syntax.Attrs): Syntax.AstDeclaredExternTypeProperty
	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const startEndLine, startEndColumn = TokenEndLine, TokenEndColumn

	next_lexeme()

	const fnNameParsed, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
		parse_name_scalars("function name")


	const fnName = fnNameParsed or "%error-id%"

	const fnNameLocation = {
		begin = vector.create(nameStartLine, nameStartColumn),
		end_ = vector.create(nameEndLine, nameEndColumn),
	}

	const matchParenType = TokenType
	const matchParenLine, matchParenColumn = TokenStartLine, TokenStartColumn

	expect_and_consume(OpenParen, "function parameter list start")

	const args = {} :: { Syntax.Binding }
	local vararg = false
	local varargAnnotation = nil :: Syntax.AstTypePack?

	if TokenType ~= CloseParen then
		vararg, _, varargAnnotation = parse_binding_list(args, true)
	end

	expect_match_and_consume(CloseParen, matchParenType, matchParenLine, matchParenColumn)

	local retTypes = parse_optional_return_type(nil)

	if not retTypes then
		retTypes = empty_return_type_pack(current_location())
	end

	const methodLocation = {
		begin = vector.create(startLine, startColumn),
		end_ = vector.create(PreviousEndLine, PreviousEndColumn),
	}

	if #args == 0 or args[1].name.value ~= "self" or args[1].annotation ~= nil then
		return {
			kind = "DeclaredExternTypeProperty",
			name = { value = fnName },
			nameLocation = fnNameLocation,
			type = report_type_error(methodLocation, {}, "'self' must be present as the unannotated first parameter"),
			isMethod = true,
			location = methodLocation,
			access = "ReadWrite",
		} :: Syntax.AstDeclaredExternTypeProperty
	end

	const params = {} :: { Syntax.AstType }
	const paramNames = {} :: { Syntax.AstArgumentName | boolean }

	for i = 2, #args do
		const arg = args[i]

		table.insert(paramNames, { name = arg.name.value, location = arg.location })

		if arg.annotation then
			table.insert(params, arg.annotation)
		else
			table.insert(
				params,
				report_type_error(methodLocation, {}, "All declaration parameters aside from 'self' must be annotated")
			)
		end
	end

	if vararg and not varargAnnotation then
		report(
			{
				begin = vector.create(startLine, startColumn),
				end_ = vector.create(startEndLine, startEndColumn),
			},
			"All declaration parameters aside from 'self' must be annotated"
		)
	end

	const fnType = {
		kind = "TypeFunction",
		location = methodLocation,
		attributes = attributes,
		generics = EmptyArray :: { Syntax.AstGenericType },
		genericPacks = EmptyArray :: { Syntax.AstGenericTypePack },
		argTypes = {
			types = params,
			tailType = varargAnnotation,
		},
		argNames = paramNames,
		returnTypes = retTypes,
	} :: Syntax.AstTypeFunction

	return {
		kind = "DeclaredExternTypeProperty",
		name = { value = fnName },
		nameLocation = fnNameLocation,
		type = fnType,
		isMethod = true,
		location = methodLocation,
		access = "ReadWrite",
	} :: Syntax.AstDeclaredExternTypeProperty
end

-- from Parser.cpp:parseTableIndexer
const function parse_table_indexer(
	access: Syntax.AstTableAccess,
	accessLoc: Syntax.Location?,
	beginType: number,
	beginLine: number,
	beginColumn: number
): (Syntax.AstTableIndexer, number, number, number, number)
	const index = parse_type(false)

	local indexerCloseLine, indexerCloseColumn = 0, 0

	if expect_match_and_consume(CloseBracket, beginType, beginLine, beginColumn) then
		indexerCloseLine, indexerCloseColumn = PreviousStartLine, PreviousStartColumn
	end

	local colonLine, colonColumn = 0, 0

	if expect_and_consume(Colon, "table field") then
		colonLine, colonColumn = PreviousStartLine, PreviousStartColumn
	end

	const result = parse_type(false)
	const beginPosition = vector.create(beginLine, beginColumn)

	const node = {
		kind = "TableIndexer",
		location = {
			begin = beginPosition,
			end_ = result.location.end_,
		},
		indexType = index,
		resultType = result,
		access = access,
		accessLocation = accessLoc,
	} :: Syntax.AstTableIndexer

	return node, indexerCloseLine, indexerCloseColumn, colonLine, colonColumn
end

-- from Parser.cpp:parseDeclaration
const function parse_declaration(start: Syntax.Location, attributes: Syntax.Attrs): Syntax.AstStat
	if #attributes ~= 0 and TokenType ~= ReservedFunction then
		return report_stat_error(
			current_location(),
			{},
			{},
			"Expected a function type declaration after attribute, but got %s instead",
			lexeme_to_string(TokenType, TokenString, TokenCodepoint)
		)
	end

	if TokenType == ReservedFunction then
		next_lexeme()

		const globalNameParsed, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
			parse_name_scalars("global function name")


		const globalName = globalNameParsed or "%error-id%"

		const globalNameLocation = {
			begin = vector.create(nameStartLine, nameStartColumn),
			end_ = vector.create(nameEndLine, nameEndColumn),
		}
		const generics, genericPacks = parse_generic_type_list(false)

		const matchParenType = TokenType
		const matchParenLine, matchParenColumn = TokenStartLine, TokenStartColumn

		expect_and_consume(OpenParen, "global function declaration")

		const args = {} :: { Syntax.Binding }
		local vararg = false
		local varargLocation = nil :: Syntax.Location?
		local varargAnnotation = nil :: Syntax.AstTypePack?

		if TokenType ~= CloseParen then
			vararg, varargLocation, varargAnnotation = parse_binding_list(args, true)
		end

		expect_match_and_consume(CloseParen, matchParenType, matchParenLine, matchParenColumn)

		local retTypes = parse_optional_return_type(nil)
		const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
		const endLine, endColumn = TokenEndLine, TokenEndColumn

		if not retTypes then
			retTypes = empty_return_type_pack({
				begin = vector.create(endStartLine, endStartColumn),
				end_ = vector.create(endLine, endColumn),
			})
		end

		const params = {} :: { Syntax.AstType }
		const paramNames = {} :: { Syntax.AstArgumentName }
		const declLocation = {
			begin = start.begin,
			end_ = vector.create(endLine, endColumn),
		}

		for _, arg in args do
			if not arg.annotation then
				return report_stat_error(declLocation, {}, {}, "All declaration parameters must be annotated")
			end

			table.insert(params, arg.annotation)
			table.insert(paramNames, { name = arg.name.value, location = arg.location })
		end

		if vararg and not varargAnnotation then
			return report_stat_error(declLocation, {}, {}, "All declaration parameters must be annotated")
		end

		return {
			kind = "StatDeclareFunction",
			location = declLocation,
			attributes = attributes,
			name = globalName,
			nameLocation = globalNameLocation,
			generics = generics,
			genericPacks = genericPacks,
			params = {
				types = params,
				tailType = varargAnnotation,
			},
			paramNames = paramNames,
			vararg = vararg,
			varargLocation = varargLocation,
			retTypes = retTypes,
		} :: Syntax.AstStatDeclareFunction
	elseif TokenType == Name and TokenString == "extern" then
		next_lexeme()

		if TokenType ~= Name then
			return report_stat_error(
				current_location(),
				{},
				{},
				"Expected `type` keyword after `extern`, but got %s instead",
				lexeme_to_string(TokenType, TokenString, TokenCodepoint)
			)
		elseif TokenString ~= "type" then
			return report_stat_error(
				current_location(),
				{},
				{},
				"Expected `type` keyword after `extern`, but got %s instead",
				TokenString
			)
		end

		next_lexeme()

		const typeStartLine, typeStartColumn = TokenStartLine, TokenStartColumn
		local typeName = parse_name_scalars("type name")

		typeName = typeName or "%error-id%"

		local superName = nil :: string?

		if TokenType == Name and TokenString == "extends" then
			next_lexeme()
			superName = parse_name_scalars("supertype name")
			superName = superName or "%error-id%"
		end

		if TokenType ~= Name then
			report(
				current_location(),
				"Expected `with` keyword before listing properties of the external type, but got %s instead",
				lexeme_to_string(TokenType, TokenString, TokenCodepoint)
			)
		elseif TokenString ~= "with" then
			report(
				current_location(),
				"Expected `with` keyword before listing properties of the external type, but got %s instead",
				TokenString
			)
		else
			next_lexeme()
		end

		const props = {} :: { Syntax.AstDeclaredExternTypeProperty }
		local indexer = nil :: Syntax.AstTableIndexer?

		while TokenType ~= ReservedEnd and TokenType ~= Eof do
			local methodAttributes = {} :: Syntax.Attrs

			if TokenType == Attribute or TokenType == AttributeOpen then
				methodAttributes = parse_attributes()

				if TokenType ~= ReservedFunction then
					return report_stat_error(
						current_location(),
						{},
						{},
						"Expected a method type declaration after attribute, but got %s instead",
						lexeme_to_string(TokenType, TokenString, TokenCodepoint)
					)
				end
			end

			if TokenType == ReservedFunction then
				table.insert(props, parse_declared_extern_type_method(methodAttributes))
			elseif TokenType == OpenBracket then
				const beginType = TokenType
				const beginLine, beginColumn = TokenStartLine, TokenStartColumn
				const beginEndLine, beginEndColumn = TokenEndLine, TokenEndColumn

				next_lexeme()

				if (TokenType == RawString or TokenType == QuotedString) and NextType == CloseBracket then
					const beginLocation = {
						begin = vector.create(beginLine, beginColumn),
						end_ = vector.create(beginEndLine, beginEndColumn),
					}
					const nameLocation = current_location()
					const chars = parse_char_array()
					const nameEnd = previous_location()

					expect_match_and_consume(CloseBracket, beginType, beginLine, beginColumn)
					expect_and_consume(Colon, "property type annotation")

					const propType = parse_type(true)

					if chars and string.find(chars, "\0", 1, true) == nil then
						table.insert(
							props,
							{
								kind = "DeclaredExternTypeProperty",
								name = { value = chars },
								nameLocation = { begin = nameLocation.begin, end_ = nameEnd.end_ },
								type = propType,
								isMethod = false,
								location = { begin = beginLocation.begin, end_ = propType.location.end_ },
								access = "ReadWrite",
							} :: Syntax.AstDeclaredExternTypeProperty
						)
					else
						report(beginLocation, "String literal contains malformed escape sequence or \\0")
					end
				elseif indexer then
					const badIndexer = parse_table_indexer("ReadWrite", nil, beginType, beginLine, beginColumn)

					report(badIndexer.location, "Cannot have more than one indexer on an extern type")
				else
					indexer = parse_table_indexer("ReadWrite", nil, beginType, beginLine, beginColumn)
				end
			else
				local access: Syntax.AstTableAccess = "ReadWrite"
				local accessLocation = nil :: Syntax.Location?

				if TokenType == Name and NextType ~= Colon then
					if TokenString == "read" then
						access = "Read"
						accessLocation = current_location()
						next_lexeme()
					elseif TokenString == "write" then
						access = "Write"
						accessLocation = current_location()
						next_lexeme()
					else
						report(current_location(), "Expected blank or 'read' or 'write' attribute, got '%s'", TokenString or "")
						next_lexeme()
					end
				end

				const propStart = current_location()
				const propName = parse_name_opt("property name")

				if not propName then
					break
				end

				expect_and_consume(Colon, "property type annotation")

				const propType = parse_type(true)

				table.insert(
					props,
					{
						kind = "DeclaredExternTypeProperty",
						name = propName.name,
						nameLocation = propName.location,
						type = propType,
						isMethod = false,
						location = { begin = propStart.begin, end_ = propType.location.end_ },
						access = access,
					} :: Syntax.AstDeclaredExternTypeProperty
				)

				if accessLocation then
					props[#props].location.begin = accessLocation.begin
				end
			end
		end

		const typeEndLine, typeEndColumn = TokenEndLine, TokenEndColumn

		next_lexeme()

		return {
			kind = "StatDeclareExternType",
			location = {
				begin = vector.create(typeStartLine, typeStartColumn),
				end_ = vector.create(typeEndLine, typeEndColumn),
			},
			name = typeName,
			superName = superName,
			props = props,
			indexer = indexer,
		} :: Syntax.AstStatDeclareExternType
	end

	const globalName = parse_name_opt("global variable name")
	if globalName then
		expect_and_consume(Colon, "global variable declaration")

		const type_ = parse_type(true)

		return {
			kind = "StatDeclareGlobal",
			location = { begin = start.begin, end_ = type_.location.end_ },
			name = globalName.name.value,
			nameLocation = globalName.location,
			type = type_,
		} :: Syntax.AstStatDeclareGlobal
	end

	return report_stat_error(start, {}, {}, "declare must be followed by an identifier, 'function', or 'extern type'")
end

-- from Parser.cpp:parseAttributeStat
const function parse_attribute_stat(): Syntax.AstStat
	const attributes, attributeStartLocation, cstAttrLists = parse_attributes()
	const type_ = TokenType

	if type_ == ReservedFunction then
		return parse_function_stat(attributes, attributeStartLocation, cstAttrLists)
	elseif type_ == ReservedLocal then
		const keywordLocation = current_location()

		return parse_local(
			attributeStartLocation,
			keywordLocation.begin,
			attributes,
			cstAttrLists,
			false
		)
	elseif type_ == Name and TokenString == "const" then
		const keywordLocation = current_location()

		next_lexeme()

		return parse_local(
			attributeStartLocation,
			keywordLocation.begin,
			attributes,
			cstAttrLists,
			true
		)
	elseif type_ == Name and TokenString == "export" then
		const keywordLocation = current_location()

		next_lexeme()

		return parse_export_value(
			attributeStartLocation,
			keywordLocation.begin,
			attributes,
			cstAttrLists
		)
	elseif Options.allowDeclarationSyntax and type_ == Name and TokenString == "declare" then
		const expr = parse_primary_expr(true)

		return parse_declaration(expr.location, attributes)
	end

	return report_stat_error(
		current_location(),
		{},
		{},
		"Expected 'function', 'local function', 'const function', 'declare function' or a function type declaration after attribute, but got %s instead",
		lexeme_to_string(TokenType, TokenString, TokenCodepoint)
	)
end

-- from Parser.cpp:parseReturn
const function parse_return(): Syntax.AstStatReturn
	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const startEndLine, startEndColumn = TokenEndLine, TokenEndColumn

	next_lexeme()

	const list: { Syntax.AstExpr } = {}
	const commaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

	if not BlockFollow[TokenType] and TokenType ~= Semicolon then
		parse_expr_list(list, commaPositions)
	end

	local end_: Syntax.Position = vector.create(startEndLine, startEndColumn)

	if #list > 0 then
		end_ = list[#list].location.end_
	end

	const node = {
		kind = "StatReturn",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = end_,
		},
		list = list,
	} :: Syntax.AstStatReturn

	if commaPositions then
		node.cstNode = {
			kind = "CstStatReturn",
			commaPositions = commaPositions,
		}
	end

	if #FunctionStack == 1 then
		if next(DeclaredExportBindings) ~= nil then
			report(
				node.location,
				"Exporting values is not compatible with top-level return (export/return conflict)"
			)
		end

		HasModuleReturn = true
	end

	return node
end

-- from Parser.cpp:parseTypeFunction
const function parse_type_function(
	start: Syntax.Location,
	exported: boolean,
	typeKeywordLine: number,
	typeKeywordColumn: number
): Syntax.AstStatTypeFunction
	const matchFunctionType = TokenType
	const matchFunctionLine, matchFunctionColumn = TokenStartLine, TokenStartColumn
	const matchFunctionEndLine, matchFunctionEndColumn = TokenEndLine, TokenEndColumn

	next_lexeme()

	const errorsAtStart = #ParseErrors

	const fnNameOpt = parse_name_opt("type function name")
	local fnName = fnNameOpt :: Syntax.Binding

	if fnName == nil then
		fnName = {
			name = { value = "%error-id%" },
			location = current_location(),
		} :: Syntax.Binding
	end

	MatchRecoveryStopOnToken[ReservedEnd] += 1

	const oldTypeFunctionDepth = TypeFunctionDepth

	TypeFunctionDepth = #FunctionStack

	const oldInClassMethodBody = InClassMethodBody

	InClassMethodBody = false

	const body = parse_function_body(
		false,
		matchFunctionType,
		matchFunctionLine,
		matchFunctionColumn,
		matchFunctionEndLine,
		matchFunctionEndColumn,
		fnName.name.value,
		nil,
		nil,
		{},
		nil,
		false
	)

	TypeFunctionDepth = oldTypeFunctionDepth
	InClassMethodBody = oldInClassMethodBody
	MatchRecoveryStopOnToken[ReservedEnd] -= 1

	const hasErrors = #ParseErrors > errorsAtStart

	const node = {
		kind = "StatTypeFunction",
		location = {
			begin = start.begin,
			end_ = body.location.end_,
		},
		name = fnName.name.value,
		nameLocation = fnName.location,
		body = body,
		exported = exported,
		hasErrors = hasErrors,
	} :: Syntax.AstStatTypeFunction

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatTypeFunction",
			typeKeywordPosition = vector.create(typeKeywordLine, typeKeywordColumn),
			functionKeywordPosition = vector.create(matchFunctionLine, matchFunctionColumn),
		}
	end

	return node
end

-- from Parser.cpp:parseTypeAlias
const function parse_type_alias(
	start: Syntax.Location,
	exported: boolean,
	typeKeywordLine: number,
	typeKeywordColumn: number
): Syntax.AstStatTypeAlias | Syntax.AstStatTypeFunction
	if TokenType == ReservedFunction then
		return parse_type_function(start, exported, typeKeywordLine, typeKeywordColumn)
	end

	const nameOpt = parse_name_opt("type name")
	local name = nameOpt :: Syntax.Binding

	if not name then
		name = {
			name = { value = "%error-id%" },
			location = current_location(),
		} :: Syntax.Binding
	end

	const genericsCommaPos: { Syntax.Position }? = if StoreCstData then {} else nil
	const genericsClosePos: { Syntax.Position }? = if StoreCstData then { vector.create(0, 0) } else nil
	const genericsOpenPos: { Syntax.Position }? = if StoreCstData then { vector.create(0, 0) } else nil

	const generics, genericPacks =
		parse_generic_type_list(true, genericsOpenPos, genericsCommaPos, genericsClosePos)

	local equalsPosition: Syntax.Position? = if StoreCstData then vector.create(0, 0) else nil

	if expect_and_consume(Assign, "type alias") then
		if equalsPosition then
			equalsPosition = vector.create(PreviousStartLine, PreviousStartColumn)
		end
	end

	const type_ = parse_type()

	const node = {
		kind = "StatTypeAlias",
		location = { begin = start.begin, end_ = type_.location.end_ },
		name = name.name.value,
		nameLocation = name.location,
		generics = generics,
		genericPacks = genericPacks,
		type = type_,
		exported = exported,
	} :: Syntax.AstStatTypeAlias

	if genericsOpenPos and genericsCommaPos and genericsClosePos and equalsPosition then
		node.cstNode = {
			kind = "CstStatTypeAlias",
			typeKeywordPosition = vector.create(typeKeywordLine, typeKeywordColumn),
			genericsOpenPosition = genericsOpenPos[1],
			genericsCommaPositions = genericsCommaPos,
			genericsClosePosition = genericsClosePos[1],
			equalsPosition = equalsPosition,
		}
	end

	return node
end

-- from Parser.cpp:parseAssignment
const function parse_assignment(initial: Syntax.AstExpr): Syntax.AstStatAssign
	if not is_expr_lvalue(initial) then
		initial = report_lvalue_error(initial)
	end

	const vars = { initial }
	const varsCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

	while TokenType == Comma do
		if varsCommaPositions then
			table.insert(varsCommaPositions, vector.create(TokenStartLine, TokenStartColumn))
		end

		next_lexeme()

		local expr = parse_primary_expr(true)

		if not is_expr_lvalue(expr) then
			expr = report_lvalue_error(expr)
		end

		table.insert(vars, expr)
	end

	local equalsLine, equalsColumn = 0, 0

	if expect_and_consume(Assign, "assignment") then
		equalsLine, equalsColumn = PreviousStartLine, PreviousStartColumn
	end

	const values: { Syntax.AstExpr } = {}
	const valuesCommaPositions: { Syntax.Position }? = if StoreCstData then {} else nil

	parse_expr_list(values, valuesCommaPositions)

	const end_ = values[#values].location

	const node = {
		kind = "StatAssign",
		location = { begin = initial.location.begin, end_ = end_.end_ },
		vars = vars,
		values = values,
	} :: Syntax.AstStatAssign

	if varsCommaPositions and valuesCommaPositions then
		node.cstNode = {
			kind = "CstStatAssign",
			varsCommaPositions = varsCommaPositions,
			equalsPosition = vector.create(equalsLine, equalsColumn),
			valuesCommaPositions = valuesCommaPositions,
		}
	end

	return node
end

-- from Parser.cpp:parseCompoundAssignment
const function parse_compound_assignment(initial: Syntax.AstExpr, op: number): Syntax.AstStatCompoundAssign
	if not is_expr_lvalue(initial) then
		initial = report_lvalue_error(initial)
	end

	const opLine, opColumn = TokenStartLine, TokenStartColumn

	next_lexeme()

	const value = Parser.parse_expr()

	const node = {
		kind = "StatCompoundAssign",
		location = { begin = initial.location.begin, end_ = value.location.end_ },
		op = op,
		var = initial,
		value = value,
	} :: Syntax.AstStatCompoundAssign

	if StoreCstData then
		node.cstNode = {
			kind = "CstStatCompoundAssign",
			opPosition = vector.create(opLine, opColumn),
		}
	end

	return node
end

-- from Parser.cpp:parseTypeList
const function parse_type_list(
	result: { Syntax.AstType },
	resultNames: { Syntax.AstArgumentName | boolean },
	commaPositions: { Syntax.Position }?,
	nameColonPositions: { Syntax.Position | boolean }?
): Syntax.AstTypePack?
	while true do
		if should_parse_type_pack() then
			return parse_type_pack()
		end

		if TokenType == Name and NextType == Colon then
			while #resultNames < #result do
				table.insert(resultNames, false)

				if nameColonPositions then
					table.insert(nameColonPositions, false)
				end
			end

			const name = {
				name = TokenString :: string,
				location = current_location(),
			}

			table.insert(resultNames, name)
			next_lexeme()

			if nameColonPositions then
				table.insert(nameColonPositions, vector.create(TokenStartLine, TokenStartColumn))
			end

			expect_and_consume(Colon)
		elseif #resultNames > 0 then
			table.insert(resultNames, false)

			if nameColonPositions then
				table.insert(nameColonPositions, false)
			end
		end

		table.insert(result, parse_type(false))

		if TokenType ~= Comma then
			break
		end

		if commaPositions then
			table.insert(commaPositions, vector.create(TokenStartLine, TokenStartColumn))
		end

		next_lexeme()

		if TokenType == CloseParen then
			report(current_location(), "Expected type after ',' but got ')' instead")

			break
		end
	end

	return nil
end

-- from Parser.cpp:parseTableType
const function parse_table_type(inDeclarationContext: boolean): Syntax.AstTypeTable
	increment_recursion_counter("type annotation")

	const props: { Syntax.AstTableProp } = {}
	const cstItems: { Syntax.CstTypeTableItem }? = if StoreCstData then {} else nil
	local indexer: Syntax.AstTableIndexer? = nil

	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const matchBraceType = TokenType
	const matchBraceLine, matchBraceColumn = TokenStartLine, TokenStartColumn

	expect_and_consume(OpenBrace, "table type")

	local isArray = false

	while TokenType ~= CloseBrace do
		local access: Syntax.AstTableAccess = "ReadWrite"
		local accessLoc: Syntax.Location? = nil

		if TokenType == Name and NextType ~= Colon then
			if TokenString == "read" then
				accessLoc = current_location()
				access = "Read"
				next_lexeme()
			elseif TokenString == "write" then
				accessLoc = current_location()
				access = "Write"
				next_lexeme()
			end
		end

		if TokenType == OpenBracket then
			const beginType = TokenType
			const beginLine, beginColumn = TokenStartLine, TokenStartColumn
			const beginEndLine, beginEndColumn = TokenEndLine, TokenEndColumn

			next_lexeme()

			if (TokenType == RawString or TokenType == QuotedString) and NextType == CloseBracket then
				const beginLocation = {
					begin = vector.create(beginLine, beginColumn),
					end_ = vector.create(beginEndLine, beginEndColumn),
				}
				local style = 0
				local depth = 0

				if StoreCstData then
					style, depth = extract_string_details()
				end

				const stringLine, stringColumn = TokenStartLine, TokenStartColumn
				local sourceString: string? = nil

				if StoreCstData then
					sourceString = TokenString
				end

				const chars = parse_char_array()

				local indexerCloseLine, indexerCloseColumn = 0, 0

				if expect_match_and_consume(CloseBracket, beginType, beginLine, beginColumn) then
					indexerCloseLine, indexerCloseColumn = PreviousStartLine, PreviousStartColumn
				end

				local colonLine, colonColumn = 0, 0

				if expect_and_consume(Colon, "table field") then
					colonLine, colonColumn = PreviousStartLine, PreviousStartColumn
				end

				const type_ = parse_type()

				if chars and string.find(chars, "\0", 1, true) == nil then
					table.insert(
						props,
						{
							kind = "TableProp",
							name = { value = chars },
							location = beginLocation,
							type = type_,
							access = access,
							accessLocation = accessLoc,
						} :: Syntax.AstTableProp
					)

					if cstItems then
						const separator = table_separator()
						const cstString = {
							kind = "CstExprConstantString",
							sourceString = sourceString,
							quoteStyle = style,
							blockDepth = depth,
						}

						table.insert(
							cstItems,
							{
								kind = "StringProperty",
								indexerOpenPosition = beginLocation.begin,
								indexerClosePosition = vector.create(indexerCloseLine, indexerCloseColumn),
								colonPosition = vector.create(colonLine, colonColumn),
								separator = separator,
								separatorPosition = cst_separator_position(separator),
								stringInfo = cstString,
								stringPosition = vector.create(stringLine, stringColumn),
							} :: Syntax.CstTypeTableItem
						)
					end
				else
					report(beginLocation, "String literal contains malformed escape sequence or \\0")
				end
			else
				if indexer then
					const badIndexerRes = parse_table_indexer(access, accessLoc, beginType, beginLine, beginColumn)

					report(badIndexerRes.location, "Cannot have more than one table indexer")
				else
					const idxNode, indexerCloseLine, indexerCloseColumn, colonLine, colonColumn =
						parse_table_indexer(access, accessLoc, beginType, beginLine, beginColumn)

					indexer = idxNode

					if cstItems then
						const separator = table_separator()

						table.insert(
							cstItems,
							{
								kind = "Indexer",

								indexerOpenPosition = vector.create(beginLine, beginColumn),
								indexerClosePosition = vector.create(indexerCloseLine, indexerCloseColumn),
								colonPosition = vector.create(colonLine, colonColumn),
								separator = separator,
								separatorPosition = cst_separator_position(separator),
							} :: Syntax.CstTypeTableItem
						)
					end
				end
			end
		elseif #props == 0 and not indexer and not (TokenType == Name and NextType == Colon) then
			const type_ = parse_type()

			isArray = true

			const nullTypePosition = vector.create(startLine, startColumn)
			const nullTypeLocation = { begin = nullTypePosition, end_ = nullTypePosition }
			const index = {
				kind = "TypeReference",
				location = nullTypeLocation,
				name = "number",
				nameLocation = nullTypeLocation,
				hasParameterList = false,
				parameters = EmptyArray :: { Syntax.AstTypeOrPack },
			} :: Syntax.AstTypeReference

			indexer = {
				kind = "TableIndexer",
				location = type_.location,
				indexType = index,
				resultType = type_,
				access = access,
				accessLocation = accessLoc,
			} :: Syntax.AstTableIndexer

			break
		else
			const nameOpt = parse_name_opt("table field")

			if not nameOpt then
				break
			end

			local colonLine, colonColumn = 0, 0

			if expect_and_consume(Colon, "table field") then
				colonLine, colonColumn = PreviousStartLine, PreviousStartColumn
			end

			const type_ = parse_type(inDeclarationContext)

			table.insert(
				props,
				{
					kind = "TableProp",
					name = nameOpt.name,
					location = nameOpt.location,
					type = type_,
					access = access,
					accessLocation = accessLoc,
				} :: Syntax.AstTableProp
			)

			if cstItems then
				const separator = table_separator()

				table.insert(
					cstItems,
					{
						kind = "Property",
						colonPosition = vector.create(colonLine, colonColumn),
						separator = separator,
						separatorPosition = cst_separator_position(separator),
					} :: Syntax.CstTypeTableItem
				)
			end
		end

		if TokenType == Comma or TokenType == Semicolon then
			next_lexeme()
		elseif TokenType ~= CloseBrace then
			break
		end
	end

	local endLine, endColumn = TokenEndLine, TokenEndColumn

	if
		not expect_match_and_consume(
			CloseBrace,
			matchBraceType,
			matchBraceLine,
			matchBraceColumn,
			true
		)
	then
		endLine, endColumn = PreviousEndLine, PreviousEndColumn
	end

	const node = {
		kind = "TypeTable",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		props = props,
		indexer = indexer,
	} :: Syntax.AstTypeTable

	if cstItems then
		node.cstNode = {
			kind = "CstTypeTable",
			items = cstItems,
			isArray = isArray,
		}
	end

	return node
end

-- from Parser.cpp:parseFunctionTypeTail
const function parse_function_type_tail(
	beginType: number,
	beginLocation: Syntax.Location,
	attributes: Syntax.Attrs,
	generics: { Syntax.AstGenericType },
	genericPacks: { Syntax.AstGenericTypePack },
	params: { Syntax.AstType },
	paramNames: { Syntax.AstArgumentName | boolean },
	varargAnnotation: Syntax.AstTypePack?
): Syntax.AstType
	increment_recursion_counter("type annotation")

	if TokenType == Colon then
		report(current_location(), "Return types in function type annotations are written after '->' instead of ':'")

		next_lexeme()
	elseif TokenType ~= SkinnyArrow and #generics == 0 and #genericPacks == 0 and #params == 0 then
		report({
			begin = beginLocation.begin,
			end_ = vector.create(PreviousEndLine, PreviousEndColumn),
		}, "Expected '->' after '()' when parsing function type; did you mean 'nil'?")

		return {
			kind = "TypeReference",
			location = beginLocation,
			name = "nil",
			nameLocation = beginLocation,
			hasParameterList = false,
			parameters = EmptyArray :: { Syntax.AstTypeOrPack },
		} :: Syntax.AstTypeReference
	else
		expect_and_consume(SkinnyArrow, "function type")
	end

	const returnType = Parser.parse_return_type()

	return {
		kind = "TypeFunction",
		location = {
			begin = beginLocation.begin,
			end_ = returnType.location.end_,
		},
		attributes = attributes,
		generics = generics,
		genericPacks = genericPacks,
		argTypes = {
			types = params,
			tailType = varargAnnotation,
		},
		argNames = paramNames,
		returnTypes = returnType,
	}
end

-- from Parser.cpp:parseFunctionType
const function parse_function_type(
allowPack: boolean, attributes: Syntax.Attrs
): (Syntax.AstType?, Syntax.AstTypePack?)
	increment_recursion_counter("type annotation")

	local forceFunctionType = (TokenType == Less)
	const beginType = TokenType
	const beginLocation = {
		begin = vector.create(TokenStartLine, TokenStartColumn),
		end_ = vector.create(TokenEndLine, TokenEndColumn),
	}

	const openGenPos: { Syntax.Position }? = if StoreCstData then { vector.create(0, 0) } else nil
	const genCommaPos: { Syntax.Position }? = if StoreCstData then {} else nil
	const closeGenPos: { Syntax.Position }? = if StoreCstData then { vector.create(0, 0) } else nil

	const generics, genericPacks = parse_generic_type_list(false, openGenPos, genCommaPos, closeGenPos)

	const paramStartType = TokenType
	const paramStartLine, paramStartColumn = TokenStartLine, TokenStartColumn
	const openArgsFound = expect_and_consume(OpenParen, "function parameters")
	const openArgsPosition = if StoreCstData
		then if openArgsFound
			then vector.create(paramStartLine, paramStartColumn)
			else vector.create(0, 0)
		else nil

	MatchRecoveryStopOnToken[SkinnyArrow] += 1

	local params = EmptyArray :: { Syntax.AstType }
	local names = EmptyArray :: { Syntax.AstArgumentName | boolean }
	const argCommaPos: { Syntax.Position }? = if StoreCstData then {} else nil
	const nameColonPos: { Syntax.Position | boolean }? = if StoreCstData then {} else nil

	local varargAnnotation: Syntax.AstTypePack? = nil

	if TokenType ~= CloseParen then
		params = {}
		names = {}
		varargAnnotation = parse_type_list(params, names, argCommaPos, nameColonPos)
	end

	const closeArgsStartLine, closeArgsStartColumn = TokenStartLine, TokenStartColumn
	const closeArgsEndLine, closeArgsEndColumn = TokenEndLine, TokenEndColumn
	local closeArgsPosition: Syntax.Position? = if StoreCstData then vector.create(0, 0) else nil

	if expect_match_and_consume(CloseParen, paramStartType, paramStartLine, paramStartColumn, true) then
		if closeArgsPosition then
			closeArgsPosition = vector.create(closeArgsStartLine, closeArgsStartColumn)
		end
	end

	MatchRecoveryStopOnToken[SkinnyArrow] -= 1

	const paramTypes = params

	if #names > 0 then
		forceFunctionType = true
	end

	const returnTypeIntroducer = (TokenType == SkinnyArrow or TokenType == Colon)

	if #params == 1 and not varargAnnotation and not forceFunctionType and not returnTypeIntroducer then
		if allowPack then
			const node = {
				kind = "TypePackExplicit",
				location = beginLocation,
				types = paramTypes,
			} :: Syntax.AstTypePackExplicit

			if argCommaPos and openArgsPosition and closeArgsPosition then
				node.cstNode = {
					kind = "CstTypePackExplicit",
					openParenthesesPosition = openArgsPosition,
					closeParenthesesPosition = closeArgsPosition,
					commaPositions = argCommaPos,
				}
			end

			return nil, node
		else
			const node = {
				kind = "TypeGroup",
				location = {
					begin = vector.create(paramStartLine, paramStartColumn),
					end_ = vector.create(closeArgsEndLine, closeArgsEndColumn),
				},
				type = params[1],
			} :: Syntax.AstTypeGroup

			if closeArgsPosition then
				node.cstNode = {
					kind = "CstTypeGroup",
					closePosition = closeArgsPosition,
				}
			end

			return node, nil
		end
	end

	if not forceFunctionType and not returnTypeIntroducer and allowPack then
		const node = {
			kind = "TypePackExplicit",
			location = beginLocation,
			types = paramTypes,
			tailType = varargAnnotation,
		} :: Syntax.AstTypePackExplicit

		if argCommaPos and openArgsPosition and closeArgsPosition then
			node.cstNode = {
				kind = "CstTypePackExplicit",
				openParenthesesPosition = openArgsPosition,
				closeParenthesesPosition = closeArgsPosition,
				commaPositions = argCommaPos,
			}
		end

		return nil, node
	end

	const returnArrowPosition =
		if StoreCstData then vector.create(TokenStartLine, TokenStartColumn) else nil
	const node = parse_function_type_tail(
		beginType,
		beginLocation,
		attributes,
		generics,
		genericPacks,
		paramTypes,
		names,
		varargAnnotation
	)

	if
		openGenPos
		and genCommaPos
		and closeGenPos
		and nameColonPos
		and argCommaPos
		and openArgsPosition
		and closeArgsPosition
		and returnArrowPosition
		and node.kind == "TypeFunction"
	then
		node.cstNode = {
			kind = "CstTypeFunction",
			openGenericsPosition = openGenPos[1],
			genericsCommaPositions = genCommaPos,
			closeGenericsPosition = closeGenPos[1],
			openArgsPosition = openArgsPosition,
			argumentNameColonPositions = nameColonPos,
			argumentsCommaPositions = argCommaPos,
			closeArgsPosition = closeArgsPosition,
			returnArrowPosition = returnArrowPosition,
		}
	end

	return node, nil
end

-- from Parser.cpp:checkUnaryConfusables
const function check_unary_confusables(): number?
	if TokenType ~= Bang then
		return nil
	end

	report(current_location(), "Unexpected '!'; did you mean 'not'?")

	return 0
end

-- from Parser.cpp:checkBinaryConfusables
const function check_binary_confusables(limit: number): number?
	const currentType = TokenType

	if currentType ~= Ampersand and currentType ~= Pipe and currentType ~= Bang then
		return nil
	end

	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const endLine, endColumn = TokenEndLine, TokenEndColumn

	if
		currentType == Ampersand
		and NextType == Ampersand
		and endLine == NextStartLine
		and endColumn == NextStartColumn
		and BinaryPriority[BinaryOp.And][1] > limit
	then
		next_lexeme()

		report({
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(TokenEndLine, TokenEndColumn),
		}, "Unexpected '&&'; did you mean 'and'?")

		return BinaryOp.And
	elseif
		currentType == Pipe
		and NextType == Pipe
		and endLine == NextStartLine
		and endColumn == NextStartColumn
		and BinaryPriority[BinaryOp.Or][1] > limit
	then
		next_lexeme()

		report({
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(TokenEndLine, TokenEndColumn),
		}, "Unexpected '||'; did you mean 'or'?")

		return BinaryOp.Or
	elseif
		currentType == Bang
		and NextType == Assign
		and endLine == NextStartLine
		and endColumn == NextStartColumn
		and BinaryPriority[BinaryOp.CompareNe][1] > limit
	then
		next_lexeme()

		report({
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(TokenEndLine, TokenEndColumn),
		}, "Unexpected '!='; did you mean '~='?")

		return BinaryOp.CompareNe
	end

	return nil
end

const ParseResultOk: NumberParseResult = "Ok"
const ParseResultImprecise: NumberParseResult = "Imprecise"
const ParseResultHexOverflow: NumberParseResult = "HexOverflow"
const ParseResultBinOverflow: NumberParseResult = "BinOverflow"
const ParseResultMalformed: NumberParseResult = "Malformed"

-- from Parser.cpp:parseNumber
const function make_number_node(
	location: Syntax.Location,
	value: number,
	parseResult: NumberParseResult,
	sourceData: string?
): Syntax.AstExprConstantNumber
	const node = {
		kind = "ExprConstantNumber",
		location = location,
		value = value,
		parseResult = parseResult,
	} :: Syntax.AstExprConstantNumber

	if StoreCstData then
		node.cstNode = { kind = "CstExprConstantNumber", value = sourceData }
	end

	return node
end

-- from Parser.cpp:parseNumber
const function parse_number(): Syntax.AstExprConstantNumber | Syntax.AstExprError
	const start = current_location()
	const data = TokenString or ""

	local sourceData: string? = nil

	if StoreCstData then
		sourceData = data
	end

	const cleanData = string.gsub(data, "_", "")

	local value = 0
	local parseResult: NumberParseResult = ParseResultOk

	if string.find(cleanData, "^0[xX]") then
		const content = string.sub(cleanData, 3)
		const significant = string.match(content, "^0*(.+)") or "0"

		if not string.find(content, "^%x+$") then
			parseResult = ParseResultMalformed
			value = 0
		elseif #significant > 16 then
			parseResult = ParseResultHexOverflow
			value = 0
		else
			const v = tonumber(cleanData)
			if v then
				value = v

				if significant ~= "0" then
					const firstNibble = HexVal[string.byte(significant, 1)]
					if firstNibble then
						const headBits = if firstNibble >= 8
							then 4
							elseif firstNibble >= 4 then 3
							elseif firstNibble >= 2 then 2
							else 1
						const bitLength = (#significant - 1) * 4 + headBits

						if bitLength > 53 then
							const requiredTrailingZeros = bitLength - 53
							local trailingZeros = 0

							for i = #significant, 1, -1 do
								const nibble = HexVal[string.byte(significant, i)]

								if nibble == nil then
									trailingZeros = -1

									break
								end

								if nibble == 0 then
									trailingZeros += 4
								else
									trailingZeros += nibble == 0 and 32 or 31 - bit32.countlz(
										bit32.band(nibble, -nibble)
									)

									break
								end
							end

							if trailingZeros < requiredTrailingZeros then
								parseResult = ParseResultImprecise
							end
						end
					else
						parseResult = ParseResultImprecise
					end
				end
			else
				parseResult = ParseResultMalformed
				value = 0
			end
		end
	elseif string.find(cleanData, "^0[bB][01]+") then
		const content = string.sub(cleanData, 3)
		const significant = string.match(content, "^0*(.+)") or "0"

		if string.find(content, "^0[bB]") or not string.find(content, "^[01]+$") then
			parseResult = ParseResultMalformed
			value = 0
		elseif #significant > 64 then
			parseResult = ParseResultBinOverflow
			value = 0
		else
			const v = tonumber(content, 2)
			if v then
				value = v

				const bitLength = #significant

				if bitLength > 53 then
					const requiredTrailingZeros = bitLength - 53
					local precise = true

					for i = bitLength, bitLength - requiredTrailingZeros + 1, -1 do
						if string.byte(significant, i) ~= 48 then
							precise = false

							break
						end
					end

					if not precise then
						parseResult = ParseResultImprecise
					end
				end
			else
				parseResult = ParseResultMalformed
				value = 0
			end
		end
	else
		const v = tonumber(cleanData)

		value = v or 0

		if v then
			if value >= 9007199254740992 and string.find(cleanData, "^%d+$") then
				const repr = string.format("%.0f", value)

				if repr ~= cleanData then
					parseResult = ParseResultImprecise
				end
			end
		else
			parseResult = ParseResultMalformed
			value = 0
		end
	end

	next_lexeme()

	if parseResult == ParseResultMalformed then
		return report_expr_error(start, {}, "Malformed number")
	end

	return make_number_node(start, value, parseResult, sourceData)
end

-- from Parser.cpp:parseInterpString
const function parse_interp_string(): Syntax.AstExprInterpString | Syntax.AstExprError
	const strings: { string } = {}
	const sourceStrings: { string }? = if StoreCstData then {} else nil
	const stringPositions: { Syntax.Position }? = if StoreCstData then {} else nil
	const expressions: { Syntax.AstExpr } = {}

	const startLine, startColumn = TokenStartLine, TokenStartColumn
	local endLine, endColumn = TokenEndLine, TokenEndColumn

	while true do
		const currentType = TokenType
		const currentStartLine, currentStartColumn = TokenStartLine, TokenStartColumn

		endLine, endColumn = TokenEndLine, TokenEndColumn

		const data = TokenString or ""

		if sourceStrings and stringPositions then
			table.insert(sourceStrings, data)
			table.insert(stringPositions, vector.create(currentStartLine, currentStartColumn))
		end

		const ok, fixedData = fixup_quoted_string(data)

		if not ok then
			next_lexeme()

			return report_expr_error(
				{
					begin = vector.create(startLine, startColumn),
					end_ = vector.create(endLine, endColumn),
				},
				{},
				"Interpolated string literal contains malformed escape sequence"
			)
		end

		next_lexeme()
		table.insert(strings, fixedData :: string)

		if currentType == InterpStringEnd or currentType == InterpStringSimple then
			break
		end

		local errorWhileChecking = false
		local t = TokenType

		if t == InterpStringMid or t == InterpStringEnd then
			errorWhileChecking = true
			next_lexeme()
			table.insert(
				expressions,
				report_expr_error(
					{
					begin = vector.create(currentStartLine, currentStartColumn),
					end_ = vector.create(endLine, endColumn),
				},
					{},
					"Malformed interpolated string, expected expression inside '{}'"
				)
			)
		elseif t == BrokenString then
			errorWhileChecking = true
			next_lexeme()
			table.insert(
				expressions,
				report_expr_error(
					{
					begin = vector.create(currentStartLine, currentStartColumn),
					end_ = vector.create(endLine, endColumn),
				},
					{},
					"Malformed interpolated string; did you forget to add a '`'?"
				)
			)
		else
			table.insert(expressions, Parser.parse_expr())
		end

		if errorWhileChecking then
			break
		end

		t = TokenType

		if t == InterpStringBegin or t == InterpStringMid or t == InterpStringEnd then
		elseif TokenType == BrokenInterpDoubleBrace then
			next_lexeme()

			return report_expr_error(
				{
					begin = vector.create(currentStartLine, currentStartColumn),
					end_ = vector.create(endLine, endColumn),
				},
				{},
				"Double braces are not permitted within interpolated strings; did you mean '\\{'?"
			)
		elseif TokenType == BrokenString or TokenType == Eof then
			if TokenType == BrokenString then
				next_lexeme()
			end

			const node = {
				kind = "ExprInterpString",
				location = {
					begin = vector.create(startLine, startColumn),
					end_ = vector.create(PreviousEndLine, PreviousEndColumn),
				},
				strings = strings,
				expressions = expressions,
			} :: Syntax.AstExprInterpString

			if sourceStrings and stringPositions then
				node.cstNode =
					{ kind = "CstExprInterpString", sourceStrings = sourceStrings, stringPositions = stringPositions }
			end

			const top = if BraceStackSize > 0 then BraceStack[BraceStackSize] else nil

			if top then
				if top == BraceType.InterpolatedString then
					report(previous_location(), "Malformed interpolated string; did you forget to add a '}'?")
				end
			else
				report(previous_location(), "Malformed interpolated string; did you forget to add a '`'?")
			end

			return node :: Syntax.AstExprInterpString
		else
			return report_expr_error(
				{
					begin = vector.create(currentStartLine, currentStartColumn),
					end_ = vector.create(endLine, endColumn),
				},
				{},
				"Malformed interpolated string, got %s",
				lexeme_to_string(TokenType, TokenString, TokenCodepoint)
			)
		end
	end

	const node = {
		kind = "ExprInterpString",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		strings = strings,
		expressions = expressions,
	} :: Syntax.AstExprInterpString

	if sourceStrings and stringPositions then
		node.cstNode =
			{ kind = "CstExprInterpString", sourceStrings = sourceStrings, stringPositions = stringPositions }
	end

	return node :: Syntax.AstExprInterpString
end

-- from Parser.cpp:parseIfElseExprTail
const function parse_if_else_expr_tail(): (Syntax.AstExpr, boolean, boolean)
	if TokenType == ReservedElseif then
		const oldRecursion = RecursionCounter

		increment_recursion_counter("expression")

		const falseExpr = Parser.parse_if_else_expr()

		RecursionCounter = oldRecursion

		return falseExpr, true, true
	end

	const hasElse = expect_and_consume(ReservedElse, "if then else expression")

	return Parser.parse_expr(), hasElse, false
end

-- from Parser.cpp:parseIfElseExprLocalCondition
const function parse_if_else_expr_local_condition(startLine: number, startColumn: number): Syntax.AstExprIfElse
	const conditionIsConst = TokenType == Name and TokenString == "const"
	const conditionKeywordLocation = current_location()

	next_lexeme()

	const binding = parse_binding(conditionIsConst)

	if TokenType == Comma then
		report(current_location(), "Expected '=' after variable name in 'if local', got ','; only a single binding is allowed")
	end

	local conditionEqualsLocation: Syntax.Location? = nil

	if expect_and_consume(Assign, "if local declaration") then
		conditionEqualsLocation = previous_location()
	end

	const condition = Parser.parse_expr()

	local thenLine, thenColumn = -1, -1
	const hasThen = expect_and_consume(ReservedThen, "if then else expression")

	if hasThen then
		thenLine, thenColumn = PreviousStartLine, PreviousStartColumn
	end

	const localsBegin = #LocalStack
	const conditionLocal = push_local(binding)

	const trueExpr = Parser.parse_expr()

	restore_locals(localsBegin)

	const elseLine, elseColumn = TokenStartLine, TokenStartColumn
	const falseExpr, hasElse, isElseIf = parse_if_else_expr_tail()

	const node = {
		kind = "ExprIfElse",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = falseExpr.location.end_,
		},
		condition = condition,
		hasThen = hasThen,
		trueExpr = trueExpr,
		hasElse = hasElse,
		falseExpr = falseExpr,
		conditionLocal = conditionLocal,
		conditionIsConst = conditionIsConst,
		conditionKeywordLocation = conditionKeywordLocation,
		conditionEqualsLocation = conditionEqualsLocation,
	} :: Syntax.AstExprIfElse

	if StoreCstData then
		node.cstNode = {
			kind = "CstExprIfElse",
			thenPosition = vector.create(thenLine, thenColumn),
			elsePosition = vector.create(elseLine, elseColumn),
			isElseIf = isElseIf,
			annotationColonPosition = binding.colonPosition,
		}
	end

	return node
end

-- from Parser.cpp:parseSimpleExpr
const function parse_simple_expr(): Syntax.AstExpr
	local attributes: Syntax.Attrs? = nil
	local cstAttrLists: { Syntax.CstAttrList }? = nil

	if TokenType == Attribute or TokenType == AttributeOpen then
		const start = current_location()

		attributes, _, cstAttrLists = parse_attributes()

		if TokenType ~= ReservedFunction then
			return report_expr_error(
				start,
				{},
				"Expected 'function' declaration after attribute, but got %s instead",
				lexeme_to_string(TokenType, TokenString, TokenCodepoint)
			)
		end
	end

	if TokenType == ReservedNil then
		const location = current_location()

		next_lexeme()

		return {
			kind = "ExprConstantNil",
			location = location,
		}
	elseif TokenType == ReservedTrue then
		const location = current_location()

		next_lexeme()

		return {
			kind = "ExprConstantBool",
			location = location,
			value = true,
		}
	elseif TokenType == ReservedFalse then
		const location = current_location()

		next_lexeme()

		return {
			kind = "ExprConstantBool",
			location = location,
			value = false,
		}
	elseif TokenType == ReservedFunction then
		const matchFunctionType = TokenType
		const matchFunctionLine, matchFunctionColumn = TokenStartLine, TokenStartColumn
		const matchFunctionEndLine, matchFunctionEndColumn = TokenEndLine, TokenEndColumn

		next_lexeme()

		const node = parse_function_body(
			false,
			matchFunctionType,
			matchFunctionLine,
			matchFunctionColumn,
			matchFunctionEndLine,
			matchFunctionEndColumn,
			nil,
			nil,
			nil,
			attributes or (EmptyArray :: Syntax.Attrs),
			cstAttrLists,
			false
		)

		return node
	elseif TokenType == Number then
		return parse_number()
	elseif TokenType == RawString or TokenType == QuotedString or TokenType == InterpStringSimple then
		return parse_string()
	elseif TokenType == InterpStringBegin then
		return parse_interp_string()
	elseif TokenType == BrokenString then
		const location = current_location()

		next_lexeme()

		return report_expr_error(location, {}, "Malformed string; did you forget to finish it?")
	elseif TokenType == BrokenInterpDoubleBrace then
		const location = current_location()

		next_lexeme()

		return report_expr_error(
			location,
			{},
			"Double braces are not permitted within interpolated strings; did you mean '\\{'?"
		)
	elseif TokenType == Dot3 then
		const location = current_location()

		if FunctionStack[#FunctionStack].Vararg then
			next_lexeme()

			return {
				kind = "ExprVarargs",
				location = location,
			}
		else
			next_lexeme()

			return report_expr_error(location, {}, "Cannot use '...' outside of a vararg function")
		end
	elseif TokenType == OpenBrace then
		return parse_table_constructor()
	elseif TokenType == ReservedIf then
		return Parser.parse_if_else_expr()
	else
		return parse_primary_expr(false)
	end
end

-- from Parser.cpp:parseAssertionExpr
const function parse_assertion_expr(): Syntax.AstExpr
	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const expr = parse_simple_expr()

	if TokenType == DoubleColon then
		const opLine, opColumn = TokenStartLine, TokenStartColumn

		next_lexeme()

		const annotation = parse_type()
		const node = {
			kind = "ExprTypeAssertion",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = annotation.location.end_,
			},
			expr = expr,
			annotation = annotation,
		} :: Syntax.AstExprTypeAssertion

		if StoreCstData then
			node.cstNode = {
				kind = "CstExprTypeAssertion",
				opPosition = vector.create(opLine, opColumn),
			}
		end

		return node
	else
		return expr
	end
end

-- from Parser.cpp:parseStat
const function parse_stat(): Syntax.AstStat
	const type_ = TokenType

	if type_ == ReservedIf then
		return Parser.parse_if()
	elseif type_ == ReservedWhile then
		return parse_while()
	elseif type_ == ReservedDo then
		return parse_do()
	elseif type_ == ReservedFor then
		return parse_for()
	elseif type_ == ReservedRepeat then
		return parse_repeat()
	elseif type_ == ReservedFunction then
		return parse_function_stat(EmptyArray :: Syntax.Attrs, nil, nil)
	elseif type_ == ReservedLocal then
		const start = current_location()

		return parse_local(start, start.begin, nil, nil, false)
	elseif type_ == ReservedReturn then
		return parse_return()
	elseif type_ == ReservedBreak then
		return parse_break()
	elseif type_ == Attribute or type_ == AttributeOpen then
		return parse_attribute_stat()
	end

	const start_line, start_column = TokenStartLine, TokenStartColumn
	const start_end_line, start_end_column = TokenEndLine, TokenEndColumn
	const expr = parse_primary_expr(true)

	if expr.kind == "ExprCall" then
		return {
			kind = "StatExpr",
			location = expr.location,
			expr = expr,
		}
	end

	if TokenType == Comma or TokenType == Assign then
		return parse_assignment(expr)
	end

	const operator = CompoundLookup[TokenType]
	if operator then
		return parse_compound_assignment(expr, operator)
	end

	local ident = nil :: string?

	if expr.kind == "ExprGlobal" then
		ident = expr.name
	elseif expr.kind == "ExprLocal" then
		ident = expr["local"] and expr["local"].name
	end

	if ident == "type" then
		return parse_type_alias(expr.location, false, expr.location.begin.x, expr.location.begin.y)
	end

	if UserDefinedClasses and ident == "class" then
		return parse_class_stat(expr.location, "None", false)
	elseif UserDefinedClasses and ident == "open" then
		if TokenType ~= Name or TokenString ~= "class" then
			return report_stat_error(expr.location, { expr }, {}, "Incomplete statement: expected a class definition after 'open'")
		end

		next_lexeme()

		return parse_class_stat(expr.location, "None", true)
	end

	if ident == "export" then
		if
			TokenType == ReservedLocal
			or TokenType == ReservedFunction
			or (
				TokenType == Name
				and (TokenString == "const" or (UserDefinedClasses and (TokenString == "class" or TokenString == "open")))
			)
		then
			return parse_export_value(expr.location, expr.location.begin, EmptyArray :: Syntax.Attrs, nil)
		elseif TokenType == Name and TokenString == "type" then
			const typeKeywordLine, typeKeywordColumn = TokenStartLine, TokenStartColumn

			next_lexeme()

			return parse_type_alias(expr.location, true, typeKeywordLine, typeKeywordColumn)
		end
	end

	if ident == "continue" then
		return parse_continue(expr.location)
	end

	if ident == "const" then
		return parse_local(expr.location, expr.location.begin, nil, nil, true)
	end

	if Options.allowDeclarationSyntax and ident == "declare" then
		return parse_declaration(expr.location, EmptyArray :: Syntax.Attrs)
	end

	if
		start_line == TokenStartLine
		and start_column == TokenStartColumn
		and start_end_line == TokenEndLine
		and start_end_column == TokenEndColumn
	then
		next_lexeme()
	end

	return report_stat_error(expr.location, { expr }, {}, "Incomplete statement: expected assignment or a function call")
end

-- from Parser.cpp:isTypeFollow
const function is_type_follow(type_: number): boolean
	return type_ == Pipe or type_ == Question or type_ == Ampersand
end

-- from Parser.cpp:parseReturnType
const function parse_return_type(): Syntax.AstTypePack
	increment_recursion_counter("type annotation")

	const begin_type, begin_line, begin_col = TokenType, TokenStartLine, TokenStartColumn
	const beginLocation = {
		begin = vector.create(begin_line, begin_col),
		end_ = vector.create(TokenEndLine, TokenEndColumn),
	}

	if TokenType ~= OpenParen then
		if should_parse_type_pack() then
			return parse_type_pack()
		else
			const type_ = parse_type(false)

			const node = {
				kind = "TypePackExplicit",
				location = type_.location,
				types = { type_ },
			} :: Syntax.AstTypePackExplicit

			if StoreCstData then
				node.cstNode = {
					kind = "CstTypePackExplicit",
				}
			end

			return node
		end
	end

	next_lexeme()

	MatchRecoveryStopOnToken[SkinnyArrow] += 1

	const result: { Syntax.AstType } = {}
	const resultNames: { Syntax.AstArgumentName | boolean } = {}
	const commaPositions: { Syntax.Position }? = if StoreCstData then {} else nil
	const nameColonPositions: { Syntax.Position | boolean }? = if StoreCstData then {} else nil

	local varargAnnotation: Syntax.AstTypePack? = nil

	if TokenType ~= CloseParen then
		varargAnnotation = parse_type_list(result, resultNames, commaPositions, nameColonPositions)
	end

	const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
	const endLine, endColumn = TokenEndLine, TokenEndColumn
	local closeParenPos: Syntax.Position? = if StoreCstData then vector.create(0, 0) else nil

	if expect_match_and_consume(CloseParen, begin_type, begin_line, begin_col, true) then
		if closeParenPos then
			closeParenPos = vector.create(endStartLine, endStartColumn)
		end
	end

	MatchRecoveryStopOnToken[SkinnyArrow] -= 1

	if TokenType ~= SkinnyArrow and #resultNames == 0 then
		if #result == 1 then
			local inner: Syntax.AstType
			local parensBelongToInnerGroup = false

			if varargAnnotation == nil and is_type_follow(TokenType) then
				const typeGroup = {
					kind = "TypeGroup",
					location = {
						begin = beginLocation.begin,
						end_ = vector.create(endLine, endColumn),
					},
					type = result[1],
				} :: Syntax.AstTypeGroup

				if StoreCstData then
					typeGroup.cstNode = {
						kind = "CstTypeGroup",
						closePosition = closeParenPos :: Syntax.Position,
					}
				end

				inner = typeGroup
				parensBelongToInnerGroup = true
			else
				inner = result[1]
			end

			const returnType = parse_type_suffix(inner, begin_line, begin_col)

			const endPos = if #result == 1
				then vector.create(endLine, endColumn)
				else returnType.location.end_

			const node = {
				kind = "TypePackExplicit",
				location = {
					begin = beginLocation.begin,
					end_ = endPos,
				},
				types = { returnType },
				tailType = varargAnnotation,
			} :: Syntax.AstTypePackExplicit

			if StoreCstData then
				if not parensBelongToInnerGroup then
					node.cstNode = {
						kind = "CstTypePackExplicit",
						openParenthesesPosition = beginLocation.begin,
						closeParenthesesPosition = closeParenPos :: Syntax.Position,
						commaPositions = commaPositions or {},
					}
				else
					node.cstNode = {
						kind = "CstTypePackExplicit",
					}
				end
			end

			return node
		end

		const node = {
			kind = "TypePackExplicit",
			location = {
				begin = beginLocation.begin,
				end_ = vector.create(endLine, endColumn),
			},
			types = result,
			tailType = varargAnnotation,
		} :: Syntax.AstTypePackExplicit

		if commaPositions then
			node.cstNode = {
				kind = "CstTypePackExplicit",
				openParenthesesPosition = beginLocation.begin,
				closeParenthesesPosition = closeParenPos :: Syntax.Position,
				commaPositions = commaPositions,
			}
		end

		return node
	end

	const returnArrowLine, returnArrowColumn = TokenStartLine, TokenStartColumn
	const tail = parse_function_type_tail(
		begin_type,
		beginLocation,
		EmptyArray :: Syntax.Attrs,
		EmptyArray :: { Syntax.AstGenericType },
		EmptyArray :: { Syntax.AstGenericTypePack },
		result,
		resultNames,
		varargAnnotation
	)

	if commaPositions and nameColonPositions and tail.kind == "TypeFunction" then
		tail.cstNode = {
			kind = "CstTypeFunction",
			openGenericsPosition = vector.create(0, 0),
			genericsCommaPositions = {},
			closeGenericsPosition = vector.create(0, 0),
			openArgsPosition = beginLocation.begin,
			argumentNameColonPositions = nameColonPositions,
			argumentsCommaPositions = commaPositions,
			closeArgsPosition = closeParenPos :: Syntax.Position,
			returnArrowPosition = vector.create(returnArrowLine, returnArrowColumn),
		}
	end

	const node = {
		kind = "TypePackExplicit",
		location = {
			begin = beginLocation.begin,
			end_ = tail.location.end_,
		},
		types = { tail },
	} :: Syntax.AstTypePackExplicit

	if StoreCstData then
		node.cstNode = {
			kind = "CstTypePackExplicit",
		}
	end

	return node
end

-- from Parser.cpp:parseSimpleType
const function parse_simple_type(allowPack: boolean, inDeclarationContext: boolean): (Syntax.AstType?, Syntax.AstTypePack?)
	increment_recursion_counter("type annotation")

	const startLine, startColumn = TokenStartLine, TokenStartColumn
	const startEndLine, startEndColumn = TokenEndLine, TokenEndColumn

	if TokenType == Attribute or TokenType == AttributeOpen then
		if not inDeclarationContext then
			return report_type_error(
				{
					begin = vector.create(startLine, startColumn),
					end_ = vector.create(startEndLine, startEndColumn),
				},
				{},
				"attributes are not allowed in declaration context"
			),
				nil
		else
			const attributes = parse_attributes()

			return parse_function_type(allowPack, attributes), nil
		end
	elseif TokenType == ReservedNil then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		next_lexeme()

		return {
			kind = "TypeReference",
			location = location,
			name = "nil",
			nameLocation = location,
			hasParameterList = false,
			parameters = EmptyArray :: { Syntax.AstTypeOrPack },
		} :: Syntax.AstTypeReference,
			nil
	elseif TokenType == ReservedTrue then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		next_lexeme()

		return {
			kind = "TypeSingletonBool",
			location = location,
			value = true,
		} :: Syntax.AstTypeSingletonBool,
			nil
	elseif TokenType == ReservedFalse then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		next_lexeme()

		return {
			kind = "TypeSingletonBool",
			location = location,
			value = false,
		} :: Syntax.AstTypeSingletonBool,
			nil
	elseif TokenType == RawString or TokenType == QuotedString then
		local style = 0
		local depth = 0
		local sourceString = nil :: string?

		if StoreCstData then
			style, depth = extract_string_details()
			sourceString = TokenString
		end

		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}
		const chars = parse_char_array()
		if chars then
			const node = {
				kind = "TypeSingletonString",
				location = location,
				value = chars,
			} :: Syntax.AstTypeSingletonString

			if StoreCstData then
				node.cstNode = {
					kind = "CstTypeSingletonString",
					sourceString = sourceString,
					quoteStyle = style,
					blockDepth = depth,
				}
			end

			return node, nil
		else
			return report_type_error(location, {}, "String literal contains malformed escape sequence"), nil
		end
	elseif TokenType == InterpStringBegin or TokenType == InterpStringSimple then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		parse_interp_string()

		return report_type_error(location, {}, "Interpolated string literals cannot be used as types"), nil
	elseif TokenType == BrokenString then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		next_lexeme()

		return report_type_error(location, {}, "Malformed string; did you forget to finish it?"), nil
	elseif TokenType == Name then
		local name, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn = parse_name_scalars("type name")

		name = name or "%error-id%"

		local nameLocation = {
			begin = vector.create(nameStartLine, nameStartColumn),
			end_ = vector.create(nameEndLine, nameEndColumn),
		}
		local prefix: string? = nil
		local prefixLoc: Syntax.Location? = nil
		local prefixPointPos: Syntax.Position? = nil
		local prefixLocal: Syntax.AstLocal? = nil

		if TokenType == Dot then
			if StoreCstData then
				prefixPointPos = vector.create(TokenStartLine, TokenStartColumn)
			end

			next_lexeme()
			prefix = name
			prefixLoc = nameLocation
			prefixLocal = LocalMap[name]
			name, nameStartLine, nameStartColumn, nameEndLine, nameEndColumn =
				parse_index_name("field name", nameLocation.end_)
			name = name or "%error-id%"
			nameLocation = {
				begin = vector.create(nameStartLine, nameStartColumn),
				end_ = vector.create(nameEndLine, nameEndColumn),
			}
		elseif TokenType == Dot3 then
			report(current_location(), "Unexpected '...' after type name; type pack is not allowed in this context")

			next_lexeme()
		elseif name == "typeof" then
			const typeofBeginType = TokenType
			const typeofBeginLine, typeofBeginColumn = TokenStartLine, TokenStartColumn
			const openParenFound = expect_and_consume(OpenParen, "typeof type")
			const expr = Parser.parse_expr()
			const endStartLine, endStartColumn = TokenStartLine, TokenStartColumn
			const endLine, endColumn = TokenEndLine, TokenEndColumn
			local closeLine, closeColumn = 0, 0

			if expect_match_and_consume(
				CloseParen,
				typeofBeginType,
				typeofBeginLine,
				typeofBeginColumn,
				false
			) then
				closeLine, closeColumn = endStartLine, endStartColumn
			end

			const node = {
				kind = "TypeTypeof",
				location = {
					begin = vector.create(startLine, startColumn),
					end_ = vector.create(endLine, endColumn),
				},
				expr = expr,
			} :: Syntax.AstTypeTypeof

			if StoreCstData then
				node.cstNode = {
					kind = "CstTypeTypeof",
					openPosition = if openParenFound
						then vector.create(typeofBeginLine, typeofBeginColumn)
						else vector.create(0, 0),
					closePosition = vector.create(closeLine, closeColumn),
				}
			end

			return node, nil
		end

		local hasParams = false
		local params = EmptyArray :: { Syntax.AstTypeOrPack }

		const openPosRef = if StoreCstData then { vector.create(0, 0) } else nil
		const commaPosRef = if StoreCstData then {} else nil
		const closePosRef = if StoreCstData then { vector.create(0, 0) } else nil

		if TokenType == Less then
			hasParams = true
			params = parse_type_params(openPosRef, commaPosRef, closePosRef)
		end

		const node = {
			kind = "TypeReference",
			location = {
				begin = vector.create(startLine, startColumn),
				end_ = vector.create(PreviousEndLine, PreviousEndColumn),
			},
			prefix = prefix,
			name = name,
			prefixLocation = prefixLoc,
			prefixLocal = prefixLocal,
			nameLocation = nameLocation,
			hasParameterList = hasParams,
			parameters = params,
		} :: Syntax.AstTypeReference

		if StoreCstData then
			node.cstNode = {
				kind = "CstTypeReference",
				prefixPointPosition = prefixPointPos,
				openParametersPosition = openPosRef and openPosRef[1] or nil,
				parametersCommaPositions = commaPosRef or {},
				closeParametersPosition = closePosRef and closePosRef[1] or nil,
			}
		end

		return node, nil
	elseif TokenType == OpenBrace then
		return parse_table_type(inDeclarationContext), nil
	elseif TokenType == OpenParen or TokenType == Less then
		return parse_function_type(allowPack, EmptyArray :: Syntax.Attrs)
	elseif TokenType == ReservedFunction then
		const location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		next_lexeme()

		return report_type_error(
			location,
			{},
			"Using 'function' as a type annotation is not supported, consider replacing with a function type annotation e.g. '(...any) -> ...any'"
		),
			nil
	else
		const astErrorLocation = {
			begin = vector.create(PreviousEndLine, PreviousEndColumn),
			end_ = vector.create(startLine, startColumn),
		}
		const parseErrorLocation = {
			begin = vector.create(PreviousEndLine, PreviousEndColumn),
			end_ = vector.create(startEndLine, startEndColumn),
		}

		return report_missing_type_error(
			parseErrorLocation,
			astErrorLocation,
			"Expected type, got %s",
			lexeme_to_string(TokenType, TokenString, TokenCodepoint)
		),
			nil
	end
end

-- from Parser.cpp:parseExpr
const function parse_expr(limit_val: number?): Syntax.AstExpr
	const limit: number = limit_val or 0
	const oldRecursion = RecursionCounter

	increment_recursion_counter("expression")

	const startLine, startColumn = TokenStartLine, TokenStartColumn
	local startPosition: Syntax.Position? = nil
	local expr: Syntax.AstExpr? = nil

	local uop: number? = UnaryOpLookup[TokenType]

	if not uop then
		uop = check_unary_confusables()
	end

	if uop then
		const opLine, opColumn = TokenStartLine, TokenStartColumn

		startPosition = vector.create(startLine, startColumn)
		next_lexeme()

		const subexpr = Parser.parse_expr(8)

		expr = {
			kind = "ExprUnary",
			location = {
				begin = startPosition,
				end_ = subexpr.location.end_,
			},
			op = uop :: number,
			expr = subexpr,
		} :: Syntax.AstExprUnary

		if StoreCstData then
			expr.cstNode = {
				kind = "CstExprOp",
				opPosition = vector.create(opLine, opColumn),
			}
		end
	else
		expr = parse_assertion_expr()
	end

	local op: number? = BinaryOpLookup[TokenType] or check_binary_confusables(limit)

	while op and BinaryPriority[op][1] > limit do
		const opLine, opColumn = TokenStartLine, TokenStartColumn

		if not startPosition then
			startPosition = vector.create(startLine, startColumn)
		end

		next_lexeme()

		const nextExpr = Parser.parse_expr(BinaryPriority[op][2])

		expr = {
			kind = "ExprBinary",
			location = {
				begin = startPosition,
				end_ = nextExpr.location.end_,
			},
			op = op :: number,
			left = expr :: Syntax.AstExpr,
			right = nextExpr,
		} :: Syntax.AstExprBinary

		if StoreCstData then
			expr.cstNode = {
				kind = "CstExprOp",
				opPosition = vector.create(opLine, opColumn),
			}
		end

		op = BinaryOpLookup[TokenType] or check_binary_confusables(limit)

		increment_recursion_counter("expression")
	end

	RecursionCounter = oldRecursion

	return expr
end

Parser.parse_stat = parse_stat
Parser.parse_return_type = parse_return_type
Parser.parse_simple_type = parse_simple_type
Parser.parse_expr = parse_expr

-- from Parser.cpp:parseChunk
const function parse_chunk(sourceText: string, parseOptions: Syntax.Options): Syntax.AstStatBlock
	Options = parseOptions
	CaptureComments = parseOptions.captureComments == true
	StoreCstData = parseOptions.storeCstData == true
	UserDefinedClasses = parseOptions.userDefinedClasses == true
	InClassMethodBody = false

	SourceBuffer = buffer.fromstring(sourceText)
	SourceSize = #sourceText

	SourceOffset = 0

	if parseOptions.parseFragment and parseOptions.parseFragment.resumePosition then
		LineNumber = parseOptions.parseFragment.resumePosition.x
		LineOffset = 0 - parseOptions.parseFragment.resumePosition.y
	else
		LineNumber = 0
		LineOffset = 0
	end

	const startColumn = 0 - LineOffset

	BraceStack = {}
	BraceStackSize = 0

	TokenType = Eof

	TokenStartLine = LineNumber
	TokenStartColumn = startColumn
	TokenEndLine = LineNumber
	TokenEndColumn = startColumn

	PreviousStartLine = LineNumber
	PreviousStartColumn = startColumn
	PreviousEndLine = LineNumber
	PreviousEndColumn = startColumn

	TokenString = nil
	TokenAux = nil
	TokenCodepoint = nil

	RecursionCounter = 0

	CommentLocations = EmptyArray :: { Syntax.Comment }
	table.clear(PendingComments)
	HotComments = EmptyArray :: { Syntax.HotComment }
	ParseErrors = EmptyArray :: { Syntax.ParseError }
	DeclaredExportBindings = EmptyArray :: { [string]: Syntax.Location }
	HasModuleReturn = false

	HotCommentHeader = true

	SuspectType = Eof
	SuspectLine = 0

	MatchRecoveryStopOnToken = table.create(312, 0)
	MatchRecoveryStopOnToken[Eof] = 1

	FunctionStack = {
		{ Vararg = true, LoopDepth = 0 },
	}

	if parseOptions.parseFragment then
		LocalStack = table.clone(parseOptions.parseFragment.localStack)
		LocalMap = table.clone(parseOptions.parseFragment.localMap)
	else
		LocalStack = {}
		LocalMap = {}
	end

	fill_next()
	next_lexeme()
	HotCommentHeader = false

	const localsBegin = #LocalStack
	const result = parse_block_no_scope()

	restore_locals(localsBegin)

	if TokenType ~= Eof then
		expect_and_consume_fail(Eof)
	end

	return result
end

-- from Parser.cpp:parseIf
function Parser.parse_if(): Syntax.AstStatIf
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	next_lexeme()

	if TokenType == ReservedLocal or (TokenType == Name and TokenString == "const" and NextType == Name) then
		return parse_if_local_condition(startLine, startColumn)
	end

	const cond = Parser.parse_expr()

	const matchThenType = TokenType
	const matchThenLine, matchThenColumn = TokenStartLine, TokenStartColumn
	const matchThenEndLine, matchThenEndColumn = TokenEndLine, TokenEndColumn

	local thenLocation: Syntax.Location? = nil

	if expect_and_consume(ReservedThen, "if statement") then
		thenLocation = {
			begin = vector.create(matchThenLine, matchThenColumn),
			end_ = vector.create(matchThenEndLine, matchThenEndColumn),
		}
	end

	const thenbody = parse_block()

	const elsebody, endLine, endColumn, elseLocation =
		parse_else_body(thenbody, matchThenType, matchThenLine, matchThenColumn)

	return {
		kind = "StatIf",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = vector.create(endLine, endColumn),
		},
		condition = cond,
		thenbody = thenbody,
		elsebody = elsebody,
		thenLocation = thenLocation,
		elseLocation = elseLocation,
	} :: Syntax.AstStatIf
end

-- from Parser.cpp:parseIfElseExpr
function Parser.parse_if_else_expr(): Syntax.AstExprIfElse
	const startLine, startColumn = TokenStartLine, TokenStartColumn

	next_lexeme()

	if TokenType == ReservedLocal or (TokenType == Name and TokenString == "const" and NextType == Name) then
		return parse_if_else_expr_local_condition(startLine, startColumn)
	end

	const condition = Parser.parse_expr()

	local thenLine, thenColumn = -1, -1
	const hasThen = expect_and_consume(ReservedThen, "if then else expression")

	if hasThen then
		thenLine, thenColumn = PreviousStartLine, PreviousStartColumn
	end

	const trueExpr = Parser.parse_expr()

	const elseLine, elseColumn = TokenStartLine, TokenStartColumn
	const falseExpr, hasElse, isElseIf = parse_if_else_expr_tail()

	const node = {
		kind = "ExprIfElse",
		location = {
			begin = vector.create(startLine, startColumn),
			end_ = falseExpr.location.end_,
		},
		condition = condition,
		hasThen = hasThen,
		trueExpr = trueExpr,
		hasElse = hasElse,
		falseExpr = falseExpr,
	} :: Syntax.AstExprIfElse

	if StoreCstData then
		node.cstNode = {
			kind = "CstExprIfElse",
			thenPosition = vector.create(thenLine, thenColumn),
			elsePosition = vector.create(elseLine, elseColumn),
			isElseIf = isElseIf,
		}
	end

	return node
end

-- from Parser.cpp:Parser::parse
function Parser.parse(source: string, options: Syntax.Options?): (boolean, Syntax.Result)
	const parseOptions = options or {} :: Syntax.Options
	const success, result = pcall(parse_chunk, source, parseOptions)

	if not success then
		if type(result) == "string" then
			error(result, 0)
		end

		if ParseErrors == EmptyArray then
			ParseErrors = {}
		end

		table.insert(ParseErrors, result :: Syntax.ParseError)

		return false,
			{
				root = nil,
				lines = 0,
				commentLocations = {},
				hotcomments = {},
				errors = ParseErrors,
			}
	end

	const lines = TokenEndLine + if SourceSize > 0 and buffer.readu8(SourceBuffer, SourceSize - 1) ~= 10 then 1 else 0

	return #ParseErrors == 0,
		{
			root = result,
			lines = lines,
			commentLocations = CommentLocations,
			hotcomments = HotComments,
			errors = ParseErrors,
		}
end

Parser.BraceType = BraceType
Parser.QuoteStyle = QuoteStyle
Parser.UnaryOp = UnaryOp
Parser.BinaryOp = BinaryOp
Parser.CstQuotes = CstQuotes

return Parser
