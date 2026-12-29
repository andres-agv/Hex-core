#include "powershell_script.hpp"

#include <QDir>
#include <QRegularExpression>

namespace hexcore::detail {

namespace {

// Con qué codificación se leen y se guardan los archivos. PowerShell 5.1 lee en
// ANSI lo que no lleva marca (los acentos de un UTF-8 salen rotos, y así se
// guardan) y no sabe escribir UTF-8 sin ella (el modelo quitó una entrada de
// `.claude.json` y rompió los acentos de todo lo demás). Aquí cada archivo
// conserva la suya, también el que ya estaba en ANSI o UTF-16, y uno nuevo sale
// en UTF-8 sin marca; con ella, los `.ps1` y `.csv`, que la necesitan
// (PowerShell 5.1 y Excel), y en ANSI `.vbs`, `.reg` e `.inf`. Si el comando
// dice otra codificación, manda; UTF8, sin marca salvo que ya la tuviera.
// `Get-Content`, `Set-Content` y `Add-Content` son funciones que llaman al de
// verdad. `Out-File` no puede serlo: `>` lo usa por dentro y, con una función
// de ese nombre, `'x' > archivo` no escribe nada. Se cambia el nombre donde el
// comando lo llama (`hexBlock`), y a lo que sale por `>` se le quita la marca
// al acabar (`hexRedirections`).
const char kFiles[] = R"hex(
function hexKind($path, $most = 50MB) {
  if (!$path -or ![IO.File]::Exists($path)) { return '' }
  try { $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete') } catch { $Error.RemoveAt(0); return '' }
  try {
    $bytes = New-Object byte[] ([Math]::Min($file.Length, $most))
    $count = $file.Read($bytes, 0, $bytes.Length)
    if (!$count) { return '' }
    $start = [BitConverter]::ToString($bytes, 0, [Math]::Min($count, 3))
    if ($start -eq 'EF-BB-BF') { return 'mark' }
    if ($start -like 'FF-FE*') { return 'Unicode' }
    if ($start -like 'FE-FF*') { return 'BigEndianUnicode' }
    if ($count -lt $file.Length) { while ($count -and ($bytes[$count - 1] -band 192) -eq 128) { --$count }; if ($count) { --$count } }
    try { [void](New-Object Text.UTF8Encoding $false, $true).GetCharCount($bytes, 0, $count); return 'UTF8' }
    catch { $Error.RemoveAt(0); return 'Default' }
  } finally { $file.Close() }
}
function hexUnmark($path) {
  if ($path -match '\.(ps[md]?1|csv)$' -or (hexKind $path 3) -ne 'mark') { return }
  try { $bytes = [IO.File]::ReadAllBytes($path); $file = [IO.File]::Open($path, 'Create'); $file.Write($bytes, 3, $bytes.Length - 3) }
  catch { $Error.RemoveAt(0) } finally { if ($file) { $file.Close() } }
}
function hexPath($given, [switch]$literal) {
  $paths = @($given)
  if ($paths.Count -ne 1 -or !$paths[0]) { return '' }
  $text = if ($paths[0] -is [IO.FileInfo]) { $paths[0].FullName } else { [string]$paths[0] }
  try {
    if (!$literal -and [Management.Automation.WildcardPattern]::ContainsWildcardCharacters($text)) {
      $found = @(Resolve-Path -Path $text -ErrorAction Ignore)
      if ($found.Count -ne 1) { return '' }
      $text = $found[0].Path
    }
    $provider = $null; $drive = $null
    $full = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($text, [ref]$provider, [ref]$drive)
    if ($provider.Name -eq 'FileSystem') { return $full }
  } catch { $Error.RemoveAt(0) }
  ''
}
function hexArguments($given) {
  $info = @{ Path = ''; Encoding = '' }; $seen = $false
  for ($i = 0; $i -lt $given.Count; ++$i) {
    $name = if ($given[$i] -is [string] -and $given[$i].PSObject.Properties['<CommandParameterName>']) { $given[$i].Trim('-', ':') } else { '' }
    if (!$name) { if (!$seen) { $info.Path = hexPath $given[$i]; $seen = $true } }
    elseif ($name -match '^(raw|wait|force|passthru|append|noclobber|nonewline|whatif|confirm|verbose|debug|usetransaction)$') { if ($given[$i].EndsWith(':')) { ++$i } }
    else {
      ++$i
      if ($name -like 'enc*') { $info.Encoding = [string]$given[$i] }
      elseif ($name -match '^(path|filepath|literalpath|pspath|lp)$') { $info.Path = hexPath $given[$i] -literal:($name -match '^(l|ps)'); $seen = $true }
    }
  }
  $info
}
function Get-Content {
  $info = hexArguments $args
  $how = @{}
  if ($MyInvocation.ExpectingInput) {
    foreach ($item in $input) {
      if (!$info.Encoding) {
        $how = @{}
        $kind = hexKind $(if ($item -is [IO.FileInfo]) { $item.FullName } else { hexPath $item })
        if ($kind -and $kind -ne 'mark') { $how.Encoding = $kind }
      }
      $item | Microsoft.PowerShell.Management\Get-Content @args @how
    }
    return
  }
  if (!$info.Encoding) { $kind = hexKind $info.Path; if ($kind -and $kind -ne 'mark') { $how.Encoding = $kind } }
  Microsoft.PowerShell.Management\Get-Content @args @how
}
$hexSave = @'
  $info = hexArguments $args
  $how = @{}
  $kind = hexKind $info.Path MOST
  if (!$info.Encoding -and $info.Path) {
    $how.Encoding = if ($kind -eq 'mark') { 'UTF8' } elseif ($kind) { $kind } elseif ($info.Path -match '\.(vbs|reg|inf)$') { 'Default' } else { 'UTF8' }
  }
  if ($MyInvocation.ExpectingInput) { $input | NAME @args @how } else { NAME @args @how }
  if ($kind -ne 'mark' -and $info.Path -and ($info.Encoding + $how.Encoding) -eq 'UTF8') { hexUnmark $info.Path }
'@
foreach ($hexName in 'Management\Set-Content', 'Management\Add-Content', 'Utility\Out-File') {
  $hexOwn = $hexName.Split('\')[1] -replace '^Out-File$', 'hexOutFile'
  Set-Item "function:$hexOwn" ([ScriptBlock]::Create($hexSave.Replace('NAME', "Microsoft.PowerShell.$hexName").Replace('MOST', $(if ($hexName -like '*Add*') { '64KB' } else { '50MB' }))))
}
$PSDefaultParameterValues['Out-File:Encoding'] = 'UTF8'
function hexBlock($text) {
  $block = [ScriptBlock]::Create($text)
  $calls = @($block.Ast.FindAll({ $args[0] -is [Management.Automation.Language.CommandAst] -and $args[0].GetCommandName() -eq 'Out-File' }, $true))
  if (!$calls.Count) { return $block }
  foreach ($one in $calls | Sort-Object { $_.Extent.StartOffset } -Descending) {
    $name = $one.CommandElements[0].Extent
    $text = $text.Remove($name.StartOffset, $name.EndOffset - $name.StartOffset).Insert($name.StartOffset, 'hexOutFile')
  }
  [ScriptBlock]::Create($text)
}
function hexRedirections($block) {
  foreach ($one in $block.Ast.FindAll({ $args[0] -is [Management.Automation.Language.FileRedirectionAst] }, $true)) {
    if (!$one.Append -and $one.Location -is [Management.Automation.Language.StringConstantExpressionAst]) { hexUnmark (hexPath $one.Location.Value -literal) }
  }
}
)hex";

}

// Lo que corre PowerShell. El comando va como texto y se lee ya dentro del
// script, así que un comando mal escrito también da su error como texto y no
// tumba el script entero. Todo lo que escribe (también los errores) sale por la
// salida normal, porque si no PowerShell manda los errores en su formato CLIXML.
// Un error de PowerShell (no solo un programa que acaba mal) cuenta como fallo.
// `sink`: adónde va cada línea; vacío, a la salida del proceso. `exitFile`: dónde
// deja su código de salida al acabar (lo que corre suelto no lo devuelve).
QString powershellScript(const QString& command, const QString& sink, const QString& exitFile) {
    // Un programa con su ruta entre comillas (`"C:\Program Files\…\mvn.cmd" -v`)
    // en PowerShell es una cadena, no algo que ejecutar: los modelos lo escriben
    // así (como en cmd) y falla siempre. Se le pone el `&` que le falta.
    static const QRegularExpression quotedProgram(
        QStringLiteral(R"(^\s*(["'])[^"']+\.(exe|cmd|bat|com|ps1)\1)"), QRegularExpression::CaseInsensitiveOption);
    QString literal = quotedProgram.match(command).hasMatch() ? QStringLiteral("& ") + command.trimmed() : command;
    // Como texto literal, sin doblar las comillas (con muchas, un comando largo
    // no cabría en la línea de Windows), salvo que él mismo traiga ese cierre.
    if (literal.contains(QLatin1String("\n'@"))) {
        literal.replace(QLatin1Char('\''), QStringLiteral("''"));
        literal = QStringLiteral("'%1'").arg(literal);
    } else {
        literal = QStringLiteral("@'\n%1\n'@").arg(literal);
    }
    // Lo primero, callar el progreso: si no, lo que hacen las funciones de
    // archivos saldría como CLIXML delante de todo.
    const QString start = QStringLiteral("[Console]::OutputEncoding = [Text.Encoding]::UTF8\n"
                                         "$ProgressPreference = 'SilentlyContinue'\n");
    const QString script = start + QString::fromUtf8(kFiles) + QStringLiteral(
                          // curl y wget son alias de Invoke-WebRequest en PowerShell 5.1,
                          // que no entiende sus opciones (`curl -s` falla siempre): si
                          // está el programa de verdad, se usa ese.
                          "foreach ($hexName in 'curl', 'wget') {\n"
                          "  if ((Test-Path \"Alias:$hexName\") -and (Get-Command \"$hexName.exe\" -CommandType "
                          "Application -ErrorAction SilentlyContinue)) { Remove-Item \"Alias:$hexName\" -Force }\n"
                          "}\n"
                          "$hexErrors = $Error.Count\n"
                          "$hexFailed = $false\n"
                          "& {\n"
                          "  try { $hexRun = hexBlock %1; & $hexRun }\n"
                          "  catch { $_; $script:hexFailed = $true }\n"
                          "  finally { if ($hexRun) { hexRedirections $hexRun } }\n"
                          // Lo que un programa escribe en stderr llega como error
                          // (NativeCommandError) aunque acabe bien (git clone, java
                          // -version): sale como su texto y no cuenta como fallo; de
                          // eso ya se encarga su código de salida.
                          "} *>&1 | ForEach-Object {\n"
                          "  if ($_ -is [Management.Automation.ErrorRecord] -and "
                          "$_.FullyQualifiedErrorId -like 'NativeCommandError*') { $_.Exception.Message } else { $_ }\n"
                          "} | Out-String -Stream -Width 200%2\n"
                          "if ($LASTEXITCODE) { %3 $LASTEXITCODE }\n"
                          "$hexNew = $Error.Count - $hexErrors\n"
                          "if ($hexNew -gt 0) { $hexNew = @($Error | Select-Object -First $hexNew | Where-Object "
                          "{ $_.FullyQualifiedErrorId -notlike 'NativeCommandError*' }).Count }\n"
                          "if ($hexFailed -or $hexNew -gt 0) { %3 1 }\n")
                          .arg(literal, sink, exitFile.isEmpty() ? QStringLiteral("exit") : QStringLiteral("hexExit"));
    if (exitFile.isEmpty())
        return script;
    QString file = QDir::toNativeSeparators(exitFile);
    file.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("function hexExit([int]$code) { Microsoft.PowerShell.Management\\Set-Content "
                          "-LiteralPath '%1' -Value $code -Encoding ASCII; exit $code }\ntry {\n")
               .arg(file) +
           script +
           // Un `exit` del propio comando no llega a `hexExit`, y aquí no se sabe
           // con qué código: se deja dicho y lo mira `exitCodeOf` en el proceso.
           QStringLiteral("hexExit 0\n} finally { if (-not (Test-Path -LiteralPath '%1')) { "
                          "Microsoft.PowerShell.Management\\Set-Content -LiteralPath '%1' -Value 'exit' "
                          "-Encoding ASCII } }\n")
               .arg(file);
}

QString encodedPowershell(const QString& script) {
    const QByteArray utf16(reinterpret_cast<const char*>(script.utf16()), script.size() * 2);
    return QString::fromLatin1(utf16.toBase64());
}

}
