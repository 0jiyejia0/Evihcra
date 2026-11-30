#include "evihcra/cli.hpp"
#include <filesystem>
#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i)
        args.push_back(std::filesystem::path(argv[i]).u8string());
    return evihcra::run_cli(args);
}
#else
int main(int argc, char **argv) {
    return evihcra::run_cli({argv, argv + argc});
}
#endif
