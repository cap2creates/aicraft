#include "app.h"

#include <string>

int main(int argc, char** argv) {
    bool headless_test = false;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--headless-test") {
            headless_test = true;
        }
    }

    aicraft::App app;
    return app.run(headless_test);
}
