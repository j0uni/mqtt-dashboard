#include "window.h"
#ifdef Q_OS_MACOS
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace {
bool ensureStream(int fd, std::FILE *stream, const char *mode) {
    struct stat status{};
    if (::fstat(fd, &status) == 0 || errno != EBADF)
        return true;
    return std::freopen("/dev/null", mode, stream) != nullptr;
}
} // namespace
#endif

int main(int argc, char **argv) {
#ifdef Q_OS_MACOS
    // Reserve missing standard descriptors before Qt opens files or sockets.
    if (!ensureStream(STDIN_FILENO, stdin, "r") || !ensureStream(STDOUT_FILENO, stdout, "w") ||
        !ensureStream(STDERR_FILENO, stderr, "w"))
        return EXIT_FAILURE;
#endif
    QApplication application(argc, argv);
    application.setOrganizationName("MQTT Dashboard");
    application.setApplicationName("MQTT Dashboard");
    application.setWindowIcon(QIcon(":/icon.png"));
    application.setStyle("Fusion");
    const auto args = application.arguments();
    const auto index = args.indexOf("--screenshot");
    if (index >= 0 && index + 1 >= args.size())
        return EXIT_FAILURE;
    auto window = std::make_unique<Window>(index >= 0);
    window->show();
    if (index >= 0)
        window->capture(args.at(index + 1));
    return application.exec();
}
