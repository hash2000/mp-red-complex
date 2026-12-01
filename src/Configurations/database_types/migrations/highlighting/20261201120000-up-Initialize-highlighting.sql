-- Schema and seed data for the highlighting database.
-- Generated from Configurations/highlighting/languages/*.yaml.

CREATE TABLE languages (
  id TEXT NOT NULL PRIMARY KEY,
  name TEXT NOT NULL,
  mime TEXT NOT NULL,
  icon TEXT,
  extensions TEXT NOT NULL
);

CREATE TABLE rules (
  language_id TEXT NOT NULL,
  pattern TEXT NOT NULL,
  end_pattern TEXT,
  style TEXT NOT NULL,
  priority NUMBER,
  FOREIGN KEY (language_id) REFERENCES languages(id) ON DELETE CASCADE
);

CREATE INDEX idx_rules_language_id ON rules(language_id);

INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('bash', 'Bash', 'text/x-sh', ':/icons/bash.png', '.sh,.bash,.bashrc,.bash_profile,.profile');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('css', 'CSS', 'text/css', NULL, '.css,.scss,.sass,.less');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('glsl', 'GLSL Shader', 'text/x-glsl', ':/icons/glsl.png', '.vert,.frag,.geom,.tesc,.tese,.comp,.glsl');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('html', 'HTML', 'text/html', NULL, '.html,.htm,.xhtml,.shtml');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('json', 'JSON', 'application/json', NULL, '.json,.jsonc,.json5,.geojson,.har,.jsonld');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('markdown', 'Markdown', 'text/markdown', ':/icons/md.png', '.md');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('plain-text', 'Text File', 'text/plane', ':/icons/glsl.png', '.txt');

INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '#[^\n]*', NULL, 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '"[^"]*"', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '''[^'']*''', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\b(if|then|else|elif|fi|case|esac|for|while|until|do|done|in|select|function|time|coproc)\b', NULL, 'keyword', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\b(alias|bg|bind|break|builtin|caller|cd|command|compgen|complete|compopt|continue|declare|dirs|disown|echo|enable|eval|exec|exit|export|false|fc|fg|getopts|hash|help|history|jobs|kill|let|local|logout|mapfile|popd|printf|pushd|pwd|read|readarray|readonly|return|set|shift|shopt|source|suspend|test|times|trap|true|type|typeset|ulimit|umask|unalias|unset|wait)\b', NULL, 'builtin', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\$\{?\w+\}?', NULL, 'variable', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\$[0-9#?!@*\-$]', NULL, 'variable', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\b[0-9]+\.?[0-9]*(?:[eE][+-]?[0-9]+)?\b|\b0[xX][0-9a-fA-F]+\b', NULL, 'number', 7);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '[<>|&!]+|&&|\|\||>>|<<|>|>>|<|<<<|&>|>&|2>|2>>|2>&1|1>&2', NULL, 'operator', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\b(-eq|-ne|-lt|-le|-gt|-ge|-z|-n|-f|-d|-e|-x|-r|-w|-s|-h|-L|-O|-G|-nt|-ot|-ef)\b', NULL, 'keyword', 13);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '<<[-]?\s*["'']?(\w+)["'']?', NULL, 'string', 15);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\$?\(\(.*\)\)', NULL, 'constant', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\$\([^)]+\)', NULL, 'escape', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '`[^`]+`', NULL, 'escape', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '^\s*(function\s+)?(\w+)\s*\(\s*\)\s*\{?', NULL, 'function', 8);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '^#!/.*$', NULL, 'shebang', 3);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\\[\\nrtabfv"''$]', NULL, 'escape', 4);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('bash', '\w+\s*=\s*\([^)]*\)', NULL, 'variable', 16);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '/\*', '\*/', 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '^[\s]*[a-zA-Z][\w-]*(?=\s*[{,])', NULL, 'selector', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\.[\w-]+', NULL, 'selector', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '#[\w-]+', NULL, 'selector', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '::?[\w-]+', NULL, 'selector', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\[[^\]]+\]', NULL, 'selector', 13);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '[\w-]+(?=\s*:)', NULL, 'property', 15);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\b[0-9]+\.?[0-9]*(?:px|em|rem|%|vh|vw|vmin|vmax|cm|mm|in|pt|pc|ex|ch|deg|rad|grad|turn|s|ms|Hz|kHz|dpi|dpcm|dppx)?\b', NULL, 'number', 16);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '#[0-9a-fA-F]{3,8}\b', NULL, 'color', 17);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\b(aliceblue|antiquewhite|aqua|aquamarine|azure|beige|bisque|black|blanchedalmond|blue|blueviolet|brown|burlywood|cadetblue|chartreuse|chocolate|coral|cornflowerblue|cornsilk|crimson|cyan|darkblue|darkcyan|darkgoldenrod|darkgray|darkgreen|darkgrey|darkkhaki|darkmagenta|darkolivegreen|darkorange|darkorchid|darkred|darksalmon|darkseagreen|darkslateblue|darkslategray|darkslategrey|darkturquoise|darkviolet|deeppink|deepskyblue|dimgray|dimgrey|dodgerblue|firebrick|floralwhite|forestgreen|fuchsia|gainsboro|ghostwhite|gold|goldenrod|gray|green|greenyellow|grey|honeydew|hotpink|indianred|indigo|ivory|khaki|lavender|lavenderblush|lawngreen|lemonchiffon|lightblue|lightcoral|lightcyan|lightgoldenrodyellow|lightgray|lightgreen|lightgrey|lightpink|lightsalmon|lightseagreen|lightskyblue|lightslategray|lightslategrey|lightsteelblue|lightyellow|lime|limegreen|linen|magenta|maroon|mediumaquamarine|mediumblue|mediumorchid|mediumpurple|mediumseagreen|mediumslateblue|mediumspringgreen|mediumturquoise|mediumvioletred|midnightblue|mintcream|mistyrose|moccasin|navajowhite|navy|oldlace|olive|olivedrab|orange|orangered|orchid|palegoldenrod|palegreen|paleturquoise|palevioletred|papayawhip|peachpuff|peru|pink|plum|powderblue|purple|red|rosybrown|royalblue|saddlebrown|salmon|sandybrown|seagreen|seashell|sienna|silver|skyblue|slateblue|slategray|slategrey|snow|springgreen|steelblue|tan|teal|thistle|tomato|turquoise|violet|wheat|white|whitesmoke|yellow|yellowgreen)\b', NULL, 'color', 17);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\b(rgb|rgba|hsl|hsla|hwb|lab|lch|oklab|oklch|color)\s*\([^)]+\)', NULL, 'color', 17);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\b(url|calc|var|min|max|clamp|attr|cubic-bezier|linear-gradient|radial-gradient|conic-gradient|repeating-linear-gradient|repeating-radial-gradient|repeating-conic-gradient|matrix|matrix3d|perspective|rotate|rotate3d|rotateX|rotateY|rotateZ|scale|scale3d|scaleX|scaleY|scaleZ|skew|skewX|skewY|translate|translate3d|translateX|translateY|translateZ)\s*\(', NULL, 'function', 17);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '"[^"]*"', NULL, 'string', 18);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '''[^'']*''', NULL, 'string', 18);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '!important\b', NULL, 'important', 20);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '@[\w-]+\b', NULL, 'at_rule', 8);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\([^)]*\)', NULL, 'media', 25);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '\b(and|or|not|only|screen|print|all|speech)\b', NULL, 'media', 25);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', '--[\w-]+', NULL, 'variable', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('css', 'var\s*\([^)]+\)', NULL, 'variable', 17);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b(if|else|for|while|do|switch|case|default|break|continue|return|discard)\b', NULL, 'keyword', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b(uniform|in|out|inout|attribute|varying|const|flat|smooth|noperspective|centroid|sample|patch|invariant|precise|highp|mediump|lowp|readonly|writeonly|coherent|volatile|restrict|layout|shared|packed|std140|std430)\b', NULL, 'builtin', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b(void|bool|int|uint|float|double|vec2|vec3|vec4|dvec2|dvec3|dvec4|bvec2|bvec3|bvec4|ivec2|ivec3|ivec4|uvec2|uvec3|uvec4|mat2|mat3|mat4|mat2x2|mat2x3|mat2x4|mat3x2|mat3x3|mat3x4|mat4x2|mat4x3|mat4x4|dmat2|dmat3|dmat4|dmat2x2|dmat2x3|dmat2x4|dmat3x2|dmat3x3|dmat3x4|dmat4x2|dmat4x3|dmat4x4|sampler1D|sampler2D|sampler3D|samplerCube|sampler1DShadow|sampler2DShadow|samplerCubeShadow|sampler1DArray|sampler2DArray|sampler1DArrayShadow|sampler2DArrayShadow|sampler2DMS|sampler2DMSArray|samplerBuffer|sampler2DRect|sampler2DRectShadow|isampler1D|isampler2D|isampler3D|isamplerCube|isampler1DArray|isampler2DArray|isamplerBuffer|isampler2DRect|usampler1D|usampler2D|usampler3D|usamplerCube|usampler1DArray|usampler2DArray|usamplerBuffer|usampler2DRect|samplerCubeArray|samplerCubeArrayShadow|isamplerCubeArray|usamplerCubeArray|image1D|image2D|image3D|imageCube|image1DArray|image2DArray|imageBuffer|image2DRect|iimage1D|iimage2D|iimage3D|iimageCube|iimage1DArray|iimage2DArray|iimageBuffer|iimage2DRect|uimage1D|uimage2D|uimage3D|uimageCube|uimage1DArray|uimage2DArray|uimageBuffer|uimage2DRect|atomic_uint|struct)\b', NULL, 'type', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b(radians|degrees|sin|cos|tan|asin|acos|atan|sinh|cosh|tanh|asinh|acosh|atanh|pow|exp|log|exp2|log2|sqrt|inversesqrt|abs|sign|floor|trunc|round|roundEven|ceil|fract|mod|modf|min|max|clamp|mix|step|smoothstep|isnan|isinf|floatBitsToInt|floatBitsToUint|intBitsToFloat|uintBitsToFloat|fma|frexp|ldexp|length|distance|dot|cross|normalize|faceforward|reflect|refract|matrixCompMult|outerProduct|transpose|determinant|inverse|lessThan|lessThanEqual|greaterThan|greaterThanEqual|equal|notEqual|any|all|not|packUnorm2x16|packUnorm4x8|packSnorm4x8|unpackUnorm2x16|unpackUnorm4x8|unpackSnorm4x8|packDouble2x32|unpackDouble2x32|packHalf2x16|unpackHalf2x16|textureSize|textureQueryLod|textureQueryLevels|texture|textureProj|textureLod|textureOffset|texelFetch|texelFetchOffset|textureProjOffset|textureLodOffset|textureProjLod|textureProjLodOffset|textureGrad|textureGradOffset|textureProjGrad|textureProjGradOffset|textureGather|textureGatherOffset|textureGatherOffsets|atomicCounterIncrement|atomicCounterDecrement|atomicCounter|atomicAdd|atomicMin|atomicMax|atomicAnd|atomicOr|atomicXor|atomicExchange|atomicCompSwap|imageLoad|imageStore|imageAtomicAdd|imageAtomicMin|imageAtomicMax|imageAtomicAnd|imageAtomicOr|imageAtomicXor|imageAtomicExchange|imageAtomicCompSwap|memoryBarrier|memoryBarrierAtomicCounter|memoryBarrierBuffer|memoryBarrierShared|memoryBarrierImage|groupMemoryBarrier|barrier|EmitVertex|EndPrimitive)\b', NULL, 'function', 20);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b(gl_Position|gl_PointSize|gl_ClipDistance|gl_CullDistance|gl_FragCoord|gl_FrontFacing|gl_FragDepth|gl_FragColor|gl_FragData|gl_VertexID|gl_InstanceID|gl_DrawID|gl_BaseVertex|gl_BaseInstance|gl_PrimitiveID|gl_InvocationID|gl_Layer|gl_ViewportIndex|gl_TessLevelOuter|gl_TessLevelInner|gl_TessCoord|gl_PatchVerticesIn|gl_GlobalInvocationID|gl_LocalInvocationID|gl_WorkGroupSize|gl_WorkGroupID|gl_NumWorkGroups|gl_MaxVertexAttribs|gl_MaxCombinedTextureImageUnits|gl_MaxDrawBuffers|gl_MaxClipDistances|gl_MaxTextureImageUnits|true|false|PI|TAU|E)\b', NULL, 'constant', 15);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '//[^\n]*', NULL, 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '/\*', '\*/', 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '"[^"]*"', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '\b[0-9]+\.?[0-9]*(?:[eE][+-]?[0-9]+)?[fF]?\b|\b0[xX][0-9a-fA-F]+\b|\b0[0-7]*\b', NULL, 'number', 7);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '^\s*#\s*(version|extension|define|undef|if|ifdef|ifndef|else|elif|endif|error|pragma|include|line)\b', NULL, 'preprocessor', 3);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('glsl', '[\+\-\*\/%=<>!&|^~?:]+|\b(and|or|xor|not|mod)\b', NULL, 'operator', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '</?[\w\-]+', NULL, 'tag', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '/?>', NULL, 'tag', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '(?<=\s)[\w\-]+(?=\s*=)', NULL, 'attribute', 15);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '=\s*"[^"]*"', NULL, 'attribute_value', 16);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '=\s*''[^'']*''', NULL, 'attribute_value', 16);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '=\s*[\w\-]+', NULL, 'attribute_value', 16);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '<!DOCTYPE[\s\S]*?>', NULL, 'doctype', 8);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('html', '&[a-zA-Z]+;|&#\d+;|&#x[0-9a-fA-F]+;', NULL, 'entity', 20);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '"[^"]*"\s*:', NULL, 'key', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '"[^"]*"', NULL, 'string', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '\b-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?\b', NULL, 'number', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '\b(?:true|false|null)\b', NULL, 'constant', 13);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '[{}\[\]:,]', NULL, 'punctuation', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '//[^\n]*', NULL, 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '/\*', '\*/', 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '\b(?:NaN|Infinity|-Infinity)\b', NULL, 'constant', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '\b0[xX][0-9a-fA-F]+\b', NULL, 'number', 14);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('json', '\\[\\"bfnrt/]|\\u[0-9a-fA-F]{4}', NULL, 'escape', 9);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^# [^\n]+$', NULL, 'heading1', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^## [^\n]+$', NULL, 'heading2', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^### [^\n]+$', NULL, 'heading3', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^#### [^\n]+$', NULL, 'heading4', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^##### [^\n]+$', NULL, 'heading5', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^###### [^\n]+$', NULL, 'heading6', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^=+$', NULL, 'heading', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^-+$', NULL, 'heading', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\*\*[^\*]+\*\*', NULL, 'strong', 20);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '__[^_]+__', NULL, 'strong', 20);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '(?<!\*)\*(?!\*)[^\*]+\*(?!\*)', NULL, 'emphasis', 21);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '(?<!_)_(?!_)[^_]+_(?!_)', NULL, 'emphasis', 21);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\*\*\*[^\*]+\*\*\*', NULL, 'strong_emphasis', 19);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '___[^_]+___', NULL, 'strong_emphasis', 19);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\*\*_[^_]+_\*\*', NULL, 'strong_emphasis', 19);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '~~[^~]+~~', NULL, 'strikethrough', 22);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\[([^\]]+)\]\(([^\)]+)\)', NULL, 'link', 25);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', 'https?://[^\s\)]+|ftp://[^\s\)]+|www\.[^\s\)]+', NULL, 'link', 26);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\[([^\]]+)\]\[([^\]]*)\]', NULL, 'link', 25);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '!\[([^\]]*)\]\(([^\)]+)\)', NULL, 'image', 27);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^> .*$', NULL, 'quote', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*[-*+] .*$', NULL, 'list', 35);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*\d+\. .*$', NULL, 'list', 35);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[-*_]{3,}$', NULL, 'rule', 40);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*[-*+] ', NULL, 'list_marker', 36);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*\d+\. ', NULL, 'list_marker', 36);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^> ', NULL, 'list_marker', 31);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\\[\*_\[\]()#\+\-\.!|~`<>]', NULL, 'escape', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '</?\w+[^>]*>', NULL, 'tag', 45);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^\|[\s\-:]+\|', NULL, 'table', 40);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^\|[^\n]+\|$', NULL, 'table', 41);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '`[^`]+`', NULL, 'fenced_code', 18);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('plain-text', '\b[0-9]+\b', NULL, 'number', 100);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('plain-text', '"[^"]*"', NULL, 'string', 0);
