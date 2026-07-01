#include "pch.h"
#include "CDeviceDriver.h"
#include <windows.h>
#include <iostream>

CDeviceDriver::CDeviceDriver() : m_pConnection(nullptr),
m_pMemory(nullptr),
m_hCommPort(INVALID_HANDLE_VALUE) // Инициализация
{}
CDeviceDriver::~CDeviceDriver() {}

// 1. Метод Init теперь просто сохраняет указатель на подключение к 1С
bool CDeviceDriver::Init(void* pConnection)
{
    m_pConnection = (IAddInDefBase*)pConnection;
    return m_pConnection != nullptr;
}

// Выгрузка. Вызывается перед уничтожением объекта
void CDeviceDriver::Done()
{
    if (m_hCommPort != INVALID_HANDLE_VALUE) {
        CloseHandle(m_hCommPort);
        m_hCommPort = INVALID_HANDLE_VALUE;
    }
    m_pConnection = nullptr;
    m_pMemory = nullptr;
}

long CDeviceDriver::GetInfo()
{
    return 2000;
}

bool CDeviceDriver::RegisterExtensionAs(wchar_t** wsExtensionName)
{
    // Регистрируем имя, по которому 1С будет понимать этот класс
    const wchar_t* name = L"CDeviceDriver";
    size_t size = (wcslen(name) + 1) * sizeof(wchar_t);

    // Память под имя ОБЯЗАТЕЛЬНО выделяем через менеджер памяти 1С!
    if (m_pMemory && m_pMemory->AllocMemory((void**)wsExtensionName, size)) {
        wcscpy_s(*wsExtensionName, wcslen(name) + 1, name);
        return true;
    }
    return false;
}

// 1. Поиск метода по его имени (русскому или английскому)
long CDeviceDriver::FindMethod(const wchar_t* wsMethodName)
{
    if (_wcsicmp(wsMethodName, L"ОткрытьПорт") == 0 || _wcsicmp(wsMethodName, L"OpenPort") == 0) {
        return eMethOpenPort;
    }
    return -1; // Метод не найден
}

// 2. Возврат имени метода по его индексу (нужно для самой платформы 1С)
const wchar_t* CDeviceDriver::GetMethodName(long lMethodNum, long lMethodAlias)
{
    if (lMethodNum == eMethOpenPort) {
        // lMethodAlias: 0 - на русском, 1 - на английском
        return (lMethodAlias == 0) ? L"ОткрытьПорт" : L"OpenPort";
    }
    return nullptr;
}

// 3. Указываем, сколько параметров принимает метод
long CDeviceDriver::GetNParams(const long lMethodNum)
{
    if (lMethodNum == eMethOpenPort) {
        return 2; // Принимает 2 параметра: НомерПорта (строка) и Скорость (число)
    }
    return 0;
}

// Возврат значений по умолчанию для параметров методов
bool ADDIN_API CDeviceDriver::GetParamDefValue(const long lMethodNum, const long lParamNum, tVariant* pvarParamDefValue)
{
    // У нашего метода ОткрытьПорт(Порт, Скорость) нет значений по умолчанию (например, Порт = "COM1")
    // Поэтому для любых индексов возвращаем false. 1С поймет, что все параметры обязательные.
    return false;
}

// Вызов метода как Процедуры (без возвращаемого значения, аналог встроенного языка 1С "Процедура ... КонецПроцедуры")
bool ADDIN_API CDeviceDriver::CallAsProc(const long lMethodNum, tVariant* paParams, const long lSizeArray)
{
    // Наш метод ОткрытьПорт возвращает результат (Истина/Ложь), поэтому он вызывается через CallAsFunc.
    // Если в будущем появится метод, не возвращающий данные (например, "ЗакрытьПорт"), мы обработаем его здесь.
    return false;

}

// 4. ТОЧКА ВХОДА: Вызов метода как функции
bool ADDIN_API CDeviceDriver::CallAsFunc(const long lMethodNum, tVariant* pvarRetValue, tVariant* paParams, const long lSizeArray)
{
    // Перед выводом широких строк через wcout настраиваем локаль потока
    //std::wcout.imbue(std::locale("rus_rus.1251"));
    setlocale(LC_ALL, "Russian");

    if (lMethodNum == eMethOpenPort) {
        if (lSizeArray < 2) return false;

        // 1. Извлекаем параметры из 1С
        wchar_t* portName = (wchar_t*)paParams[0].pwstrVal; // Имя порта (например, L"COM10")
        long baudRate = paParams[1].lVal;        // Скорость (например, 9600)

        // Если порт уже был открыт — закрываем старый
        if (m_hCommPort != INVALID_HANDLE_VALUE) {
            CloseHandle(m_hCommPort);
            m_hCommPort = INVALID_HANDLE_VALUE;
        }

        // 2. Формируем полное имя порта с префиксом \\.\ для поддержки портов > COM9
        std::wstring fullPortName = L"\\\\.\\" + std::wstring(portName);

        // 3. Открываем порт через WinAPI
        m_hCommPort = CreateFileW(
            fullPortName.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,                             // Монопольный доступ
            NULL,                          // Атрибуты безопасности
            OPEN_EXISTING,                 // Только существующий порт
            0,                             // Синхронный режим (для начала делаем без OVERLAPPED)
            NULL
        );

        bool success = false;

        if (m_hCommPort != INVALID_HANDLE_VALUE) {
            // 4. Настраиваем скорость и параметры (8N1 - 8 бит, без четности, 1 стоповый)
            DCB dcbSerialParams = { 0 };
            dcbSerialParams.DCBlength = sizeof(dcbSerialParams);

            if (GetCommState(m_hCommPort, &dcbSerialParams)) {
                dcbSerialParams.BaudRate = baudRate;
                dcbSerialParams.ByteSize = 8;
                dcbSerialParams.StopBits = ONESTOPBIT;
                dcbSerialParams.Parity = NOPARITY;

                if (SetCommState(m_hCommPort, &dcbSerialParams)) {

                    // 5. Настраиваем таймауты, чтобы чтение не зависало бесконечно
                    COMMTIMEOUTS timeouts = { 0 };
                    timeouts.ReadIntervalTimeout = 50;  // Макс. время между байтами
                    timeouts.ReadTotalTimeoutConstant = 50;  // Общий таймаут чтения
                    timeouts.ReadTotalTimeoutMultiplier = 10;
                    timeouts.WriteTotalTimeoutConstant = 50;  // Таймаут записи
                    timeouts.WriteTotalTimeoutMultiplier = 10;

                    if (SetCommTimeouts(m_hCommPort, &timeouts)) {
                        success = true; // Порт успешно открыт и настроен!
                    }
                }
            }

            // Если на каком-то шаге настройки произошла ошибка — закрываем дескриптор
            if (!success) {
                CloseHandle(m_hCommPort);
                m_hCommPort = INVALID_HANDLE_VALUE;
            }
        }

        // Вывод отладки в консоль тестера
        wprintf(L"[ВК] Открытие порта %s: %s\n", portName, success ? L"УСПЕХ" : L"ОШИБКА");

        // Возвращаем результат типа Булево обратно в 1С / тестер
        pvarRetValue->vt = VTYPE_BOOL;
        pvarRetValue->bVal = success;
        return true;
    }
    return false;
}

// --- Глобальные функции экспорта DLL ---

extern "C" long __cdecl GetClassObject(const wchar_t* clsName, IComponentBase** pInterface)
{
    if (!*pInterface) {
        *pInterface = (IComponentBase*)(new CDeviceDriver());
        return 0; // 0 = S_OK в терминологии 1С
    }
    return -1;
}

extern "C" long __cdecl DestroyObject(IComponentBase** pInterface)
{
    if (*pInterface) {
        delete* pInterface;
        *pInterface = nullptr;
        return 0;
    }
    return -1;
}

extern "C" AppCapabilities __cdecl SetPlatformCapabilities(const AppCapabilities capabilities)
{
    // Просто возвращаем переданные возможности платформы, 
    // подтверждая, что компонента готова с ними работать.
    return capabilities;
}