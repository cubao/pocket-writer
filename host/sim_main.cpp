#include <iostream>

#include "host_files.h"
#include "simulator.h"

int main(int argc, char** argv) try {
  if (argc != 3 || std::string_view(argv[1]) != "--root") {
    std::cerr << "Usage: pocket-writer-sim --root <draft directory>\n";
    return 2;
  }
  writer::HostFiles files(argv[2]);
  writer::Documents documents(files);
  if (SDL_Init(SDL_INIT_VIDEO) < 0) throw std::runtime_error(SDL_GetError());
  {
    writer::host::Simulator sim(documents);
    std::cout << "本机键盘已接入。F1 菜单，i 插入，F2 中英，Esc 返回，:sync 本机同步。" << std::endl;
    while (sim.step(SDL_GetTicks())) SDL_Delay(sim.device().mode() == writer::Device::Mode::Sharing ? 2 : 8);
  }
  SDL_Quit();
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  SDL_Quit();
  return 1;
}
