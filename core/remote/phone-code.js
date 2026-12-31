"use strict";
// Los colores del código en la página del móvil: los mismos que en la ventana
// (app/markdown_highlight.cpp). Van repetidos porque aquí pinta el navegador, y
// MarkdownTest comprueba que los dos dan lo mismo. Sin nada de la página: lo usan
// phone-markdown.js, phone-desk.js y phone-agent.js (los colores del tema).

const CODE_COLORS = {
  dark: { keyword: "#c3a6e0", type: "#86c3d6", function: "#dcc08f", string: "#a7cc8e", number: "#e0a37f", comment: "#84857f", directive: "#d39bb0" },
  light: { keyword: "#8a4fb8", type: "#1f7a99", function: "#8f6210", string: "#3b7a28", number: "#b0552a", comment: "#86878b", directive: "#a8456b" }
};

const codeWords = list => new Set(list.split(" "));
const CODE_FAMILIES = {
  python: codeWords("python py python3 py3 gdscript"),
  shell: codeWords("bash sh shell zsh fish console powershell ps1 pwsh ruby rb yaml yml toml ini conf cfg r perl pl makefile make cmake dockerfile docker nix elixir ex exs bat cmd batch"),
  sql: codeWords("sql mysql postgres postgresql sqlite plsql tsql haskell hs"),
  lua: codeWords("lua luau"),
  markup: codeWords("html htm xml svg xhtml vue svelte xaml plist"),
  css: codeWords("css scss sass less"),
  json: codeWords("json jsonc json5 geojson"),
  plain: codeWords("text txt plaintext plain output log diff md markdown csv")
};
const CODE_SYNTAX = {
  clike: {
    line: ["//"], open: "/*", close: "*/", backticks: true, directives: true, decorators: true, upperIsType: true,
    keywords: codeWords("if else for while do switch case default break continue return goto try catch throw throws finally new "
      + "delete class struct union enum namespace using typedef template typename public private protected "
      + "internal virtual override final static const constexpr consteval volatile extern inline sizeof alignof "
      + "decltype auto mutable explicit friend operator noexcept true false nullptr NULL this import package "
      + "export from function var let async await yield interface implements extends instanceof typeof in of "
      + "fn mut impl trait pub mod use crate self Self match loop where unsafe move ref dyn func go defer chan "
      + "map range type select fallthrough val fun object when is as null undefined super readonly abstract "
      + "sealed record get set out lazy guard let defer echo require include signal property readonly"),
    types: codeWords("void int char short long float double bool boolean byte unsigned signed size_t ssize_t uint8_t "
      + "uint16_t uint32_t uint64_t int8_t int16_t int32_t int64_t string String str usize isize u8 u16 u32 u64 "
      + "i8 i16 i32 i64 f32 f64 number any never unknown object symbol bigint wchar_t char8_t char16_t char32_t "
      + "rune error uint uintptr float32 float64 complex64 complex128 vec2 vec3 vec4 mat4 real")
  },
  python: {
    line: ["#"], tripleQuotes: true, decorators: true, upperIsType: true,
    keywords: codeWords("def class if elif else for while in not and or is return import from as with try except finally raise "
      + "pass break continue lambda yield global nonlocal assert del None True False async await match case "
      + "self cls extends func var const signal"),
    types: codeWords("int float str bool bytes list dict set tuple object complex bytearray frozenset")
  },
  shell: {
    line: ["#"], variables: true,
    keywords: codeWords("if then else elif fi for in do done while until case esac function return local export readonly "
      + "declare set unset source exit shift true false def end class module require unless begin rescue "
      + "ensure yield nil self param foreach switch break continue try catch finally throw goto call echo "
      + "setlocal endlocal not exist defined")
  },
  sql: {
    line: ["--"], open: "/*", close: "*/",
    keywords: codeWords("select from where insert into values update set delete create table drop alter add column join left "
      + "right inner outer full cross on and or not null is in as order by group having limit offset primary "
      + "key foreign references index unique distinct union all default exists between like case when then "
      + "else end begin commit rollback transaction view trigger returns return if declare asc desc constraint "
      + "check true false with recursive module where import data type class instance let do of"),
    types: codeWords("integer int bigint smallint text varchar char boolean bool real float double numeric "
      + "decimal date time timestamp blob serial uuid json jsonb")
  },
  lua: {
    line: ["--"],
    keywords: codeWords("local function end if then else elseif for in do while repeat until return nil true "
      + "false and or not break goto self")
  },
  markup: { open: "<!--", close: "-->" },
  css: { open: "/*", close: "*/", keywords: codeWords("important media import keyframes from to and not only screen root") },
  json: { keywords: codeWords("true false null") }
};

function codeSyntax(language) {
  const l = String(language || "").toLowerCase();
  // Sin lenguaje, o uno que no se conoce: casi siempre algo de la familia de C.
  const family = Object.keys(CODE_FAMILIES).find(f => CODE_FAMILIES[f].has(l)) || "clike";
  const s = Object.assign({ family, line: [], keywords: new Set(), types: new Set() }, CODE_SYNTAX[family]);
  if (l === "php") { s.line = ["//", "#"]; s.variables = true; }
  if (["bash", "sh", "zsh", "shell"].includes(l)) s.backticks = true;
  if (["powershell", "ps1", "pwsh"].includes(l)) { s.open = "<#"; s.close = "#>"; s.caseless = true; }
  if (["bat", "cmd", "batch"].includes(l)) { s.line = ["::", "REM "]; s.caseless = true; }
  if (family === "sql") s.caseless = l !== "haskell" && l !== "hs";
  return s;
}

const isCodeDigit = c => c >= "0" && c <= "9";
// Letra de cualquier idioma: la que tiene mayúscula y minúscula, o fuera del latín.
const isCodeLetter = c => c !== undefined && (c.toLowerCase() !== c.toUpperCase() || c > "\u02af");
const isCodeWord = c => c !== undefined && (isCodeLetter(c) || isCodeDigit(c) || c === "_");
const isCodeSpace = c => c === " " || c === "\t" || c === "\n" || c === "\r";

// Parte el código en trozos seguidos, [clase, texto]; la clase vacía es texto llano.
function codeRuns(code, language) {
  const s = codeSyntax(language), n = code.length, runs = [];
  if (s.family === "plain") return n ? [["", code]] : [];
  let i = 0, inTag = false;
  const take = (end, kind) => {
    end = Math.min(end, n);
    const last = runs[runs.length - 1];
    if (last && last[0] === kind) last[1] += code.slice(i, end);
    else runs.push([kind, code.slice(i, end)]);
    i = end;
  };
  const until = (mark, from) => { const at = code.indexOf(mark, from); return at < 0 ? n : at + mark.length; };
  const lineEnd = from => { const at = code.indexOf("\n", from); return at < 0 ? n : at; };
  const atLineStart = at => {
    for (let k = at - 1; k >= 0 && code[k] !== "\n"; --k) if (!isCodeSpace(code[k])) return false;
    return true;
  };
  const comments = start => {
    const here = code.substr(i, start.length);
    if (s.caseless ? here.toLowerCase() !== start.toLowerCase() : here !== start) return false;
    // «#» solo cuenta si empieza palabra (en el shell, $# o a#b no lo son).
    if (start === "#" && i > 0 && !isCodeSpace(code[i - 1])) return false;
    return !(isCodeLetter(start[0]) && !atLineStart(i));
  };
  while (i < n) {
    const c = code[i];
    if (s.open && code.startsWith(s.open, i)) { take(until(s.close, i + s.open.length), "comment"); continue; }
    if (s.line.some(comments)) { take(lineEnd(i), "comment"); continue; }
    if (s.directives && c === "#" && atLineStart(i)) {
      const slash = code.indexOf("//", i), end = lineEnd(i);
      take(slash >= 0 && slash < end ? slash : end, "directive");
      continue;
    }
    if (s.decorators && c === "@" && (isCodeLetter(code[i + 1]) || code[i + 1] === "_")) {
      let end = i + 1;
      while (isCodeWord(code[end]) || code[end] === ".") ++end;
      take(end, "directive");
      continue;
    }
    if (s.family === "markup") {
      if (c === "<") {
        let end = i + 1;
        if (code[end] === "/" || code[end] === "!" || code[end] === "?") ++end;
        while (isCodeWord(code[end]) || code[end] === "-" || code[end] === ":") ++end;
        take(i + 1, "");
        if (end > i) take(end, "keyword");
        inTag = true;
        continue;
      }
      if (c === ">") inTag = false;
      if (c === ">" || !inTag) { take(i + 1, ""); continue; }
    }
    if (s.tripleQuotes && (code.startsWith('"""', i) || code.startsWith("'''", i))) {
      take(until(code.substr(i, 3), i + 3), "string");
      continue;
    }
    if (c === '"' || c === "'" || (s.backticks && c === "`")) {
      // Un apóstrofo pegado a una palabra (don't, el 'a de Rust) no abre cadena.
      if (c === "'" && i > 0 && isCodeWord(code[i - 1])) { take(i + 1, ""); continue; }
      let end = i + 1;
      while (end < n && code[end] !== c) {
        if (code[end] === "\\" && s.family !== "shell") ++end;
        else if (code[end] === "\n" && c !== "`") break;
        ++end;
      }
      take(end + 1, "string");
      continue;
    }
    if (s.variables && c === "$" && i + 1 < n) {
      let end = i + 1;
      if (code[end] === "{") { const close = code.indexOf("}", end); end = close < 0 ? end : close + 1; }
      else while (isCodeWord(code[end])) ++end;
      if (end > i + 1) { take(end, "type"); continue; }
    }
    // Números: no los que van pegados a una palabra (x1, utf8).
    if (isCodeDigit(c) && !isCodeWord(code[i - 1])) {
      let end = i + 1;
      while (isCodeWord(code[end]) || (code[end] === "." && end + 1 < n && isCodeDigit(code[end + 1]))) ++end;
      take(end, "number");
      continue;
    }
    if (s.family === "css" && c === "#" && isCodeWord(code[i + 1]) && code[i + 1] !== "_") {
      let end = i + 1;
      while (isCodeWord(code[end])) ++end;
      take(end, "number");
      continue;
    }
    if (isCodeLetter(c) || c === "_") {
      let end = i + 1;
      while (isCodeWord(code[end]) || ((s.family === "css" || s.family === "markup") && code[end] === "-")) ++end;
      const word = code.slice(i, end), key = s.caseless ? word.toLowerCase() : word;
      let next = end;
      while (code[next] === " " || code[next] === "\t") ++next;
      take(end, s.family === "markup" ? "type"          // un atributo
        : s.keywords.has(key) ? "keyword"
        : s.types.has(key) ? "type"
        : code[next] === "(" && s.family !== "css" ? "function"
        : s.family === "css" && code[next] === ":" ? "type"   // una propiedad
        : s.upperIsType && word.length > 1 && c !== "_" && c !== c.toLowerCase() ? "type" : "");
      continue;
    }
    take(i + 1, "");
  }
  return runs;
}

// Todo se escapa aquí: del código no sale ninguna etiqueta suya.
function codeHtml(code, language) {
  const safe = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  return codeRuns(String(code ?? ""), language)
    .map(([kind, text]) => kind ? '<span class="code-' + kind + '">' + safe(text) + "</span>" : safe(text)).join("");
}
