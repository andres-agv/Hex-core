// Las herramientas del modo agente que trae Hex. Es el único sitio que las
// nombra: `ChatSession` las recibe como cualquier otra (`addAgentTool`).
#include "builtin_tools.hpp"

#include "hexcore/disk_change_tools.hpp"
#include "hexcore/disk_tools.hpp"
#include "hexcore/file_tools.hpp"
#include "hexcore/file_writer.hpp"
#include "hexcore/program_closer.hpp"
#include "hexcore/program_opener.hpp"
#include "hexcore/system_monitor.hpp"
#include "hexcore/command_runner.hpp"
#include "hexcore/program_downloader.hpp"
#include "hexcore/program_installer.hpp"
#include "hexcore/trash_tool.hpp"

namespace hexcore::detail {

QList<ChatTool*> agentTools(QObject* parent) {
    // La papelera es una entrada con dos herramientas: mandar a ella y vaciarla.
    return {new DiskExplorer(parent), new TrashTool(parent), new BinEmptier(parent),
            new TrashTool(parent, TrashTool::Mode::ForGood), new ItemMover(parent), new ProgramOpener(parent),
            new ProgramCloser(parent), new ProgramFinder(parent), new ProgramInstaller(parent), new ProgramDownloader(parent), new SystemMonitor(parent), new FileReader(parent), new FileWriter(parent),
            new CommandRunner(parent)};
}

}
