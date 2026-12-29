#include <Windows.h>

#include <cstdlib>

int main(int argc, char* argv[])
{
    if (argc != 2)
        return 1;
    char* end = nullptr;
    const auto value = std::strtoull(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || value == 0)
        return 1;
    const auto parent = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(value));
    const auto wait = WaitForSingleObject(parent, INFINITE);
    CloseHandle(parent);
    if (wait != WAIT_OBJECT_0)
        return 1;
    return 0;
}
