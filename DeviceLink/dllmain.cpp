// dllmain.cpp : Определяет точку входа для приложения DLL.
#include "pch.h"

// Глобальная переменная для хранения дескриптора модуля нашей DLL
HMODULE g_hModule = NULL;

BOOL APIENTRY DllMain( HMODULE hModule,
                       DWORD  ul_reason_for_call,
                       LPVOID lpReserved
                     )
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
        // КРИТИЧЕСКИ ВАЖНО ДЛЯ 1С: отключаем вызовы DLL при создании/уничтожении потоков платформы
        ::DisableThreadLibraryCalls(hModule);
        // Сохраняем дескриптор нашей библиотеки
        g_hModule = hModule;
        break;

    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
    case DLL_PROCESS_DETACH:
        break;
    }
    return TRUE;
}

