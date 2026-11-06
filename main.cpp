#include <cstdio>
#include <exception>
#include <string>

#include "./bench/config.hpp"
#include "./bench/harness.hpp"
#include "./bench/topology.hpp"

int main(int argc, char** argv) {
    Config cfg;
    std::string error;
    if (!parse_args(argc, argv, cfg, error)) {
        std::fprintf(stderr, "error: %s\n\n", error.c_str());
        print_usage(stderr);
        return 2;
    }
    if(cfg.help){
        print_usage(stdout);
        return 0;
    }
    if(cfg.show_topology){
        detect_topology().print(stdout);
        return 0;
    }
    try{
        return run(cfg);
    }
    catch (const std::exception& e){
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}