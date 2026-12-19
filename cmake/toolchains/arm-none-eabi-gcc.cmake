# 交叉编译工具链文件。CMake 在 project() 检测编译器之前读取它。
# 系统名必须是 Generic：这里不生成 Windows/Linux 程序，只生成裸机 ELF/BIN。
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# 编译器自检时只生成静态库，不尝试链接出宿主可执行文件。
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# 使用 PATH 中的 arm-none-eabi-gcc；objcopy/size 也由同一套工具链提供。
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
