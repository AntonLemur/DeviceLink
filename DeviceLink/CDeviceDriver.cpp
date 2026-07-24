#include "pch.h"
#include "CDeviceDriver.h"
#include <windows.h>
#include <vector>
#include <iomanip>
#include <sstream>
#include <iostream>

//uint32_t convToShortWchar(WCHAR_T** Dest, const wchar_t* Source, uint32_t len = 0)
//{
//    if (!len)
//        len = ::wcslen(Source) + 1;
//
//    if (!*Dest)
//        *Dest = new WCHAR_T[len];
//
//    WCHAR_T* tmpShort = *Dest;
//    wchar_t* tmpWChar = (wchar_t*)Source;
//    uint32_t res = 0;
//
//    ::memset(*Dest, 0, len * sizeof(WCHAR_T));
//    do
//    {
//        *tmpShort++ = (WCHAR_T)*tmpWChar++;
//        ++res;
//    } while (len-- && *tmpWChar);
//
//    return res;
//}

// Вспомогательная функция для перевода HEX-строки в массив байт
std::vector<unsigned char> HexToBytes(const std::wstring& hex) {
    std::vector<unsigned char> bytes;
    for (size_t i = 0; i < hex.length(); i += 2) {
        std::wstring byteString = hex.substr(i, 2);
        unsigned char byte = (unsigned char)wcstoul(byteString.c_str(), NULL, 16);
        bytes.push_back(byte);
    }
    return bytes;
}

// Вспомогательная функция: перевод массива байт в HEX-строку
std::wstring BytesToHex(const unsigned char* bytes, DWORD length) {
    std::wstringstream wss;
    for (DWORD i = 0; i < length; ++i) {
        wss << std::setw(2) << std::setfill(L'0') << std::hex << (int)bytes[i];
    }
    std::wstring s = wss.str();
    // Переводим в верхний регистр (опционально)
    for (auto& c : s) c = towupper(c);
    return s;
}

CDeviceDriver::CDeviceDriver() : m_pConnection(nullptr),
m_pMemory(nullptr),
m_hCommPort(INVALID_HANDLE_VALUE), // Инициализация
m_stopThread(false) // Изначально поток не должен останавливаться
{}
CDeviceDriver::~CDeviceDriver() {}

// 1. Метод Init теперь просто сохраняет указатель на подключение к 1С
bool CDeviceDriver::Init(void* pConnection)
{
    m_pConnection = static_cast<IAddInDefBase*>(pConnection);

    if (m_pConnection) {
        m_pConnection->SetEventBufferDepth(100);
        //::MessageBoxW(NULL, L"ВК: Буфер событий 1С настроен на 100 элементов!", L"Отладка Native API", MB_OK);
    }

    return m_pConnection != nullptr;
}

// Выгрузка. Вызывается перед уничтожением объекта
void CDeviceDriver::Done()
{
    // 1. Сигнализируем потоку, что нужно завершить работу
    m_stopThread = true;

    // 2. Ждем, пока поток физически завершится
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    // 3. Теперь безопасно закрываем порт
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

bool ADDIN_API CDeviceDriver::RegisterExtensionAs(WCHAR_T** wsExtensionName)
{
    // Отладочное окно для проверки шага
    //::MessageBoxW(NULL, L"Шаг 6: 1С зашла в RegisterExtensionAs()", L"Отладка ВК", MB_OK);

    const WCHAR_T* wsName = (const WCHAR_T*)L"DeviceLink";
    int iActualSize = static_cast<int>(wcslen((const wchar_t*)wsName) + 1);

    // Используем указатель на память, сохраненный в setMemManager
    if (m_pMemory)
    {
        // В x64 размер выделяемой памяти должен быть строго в байтах: количество символов * sizeof(WCHAR_T)
        if (m_pMemory->AllocMemory((void**)wsExtensionName, iActualSize * sizeof(WCHAR_T)))
        {
            // Копируем память через безопасный memcpy
            memcpy(*wsExtensionName, wsName, iActualSize * sizeof(WCHAR_T));
            //::convToShortWchar(wsExtensionName, wsName, iActualSize);

            //::MessageBoxW(NULL, L"Шаг 6.1: Имя класса успешно зарегистрировано в памяти 1С!", L"Отладка ВК", MB_OK);
            return true;
        }
    }

    ::MessageBoxW(NULL, L"Ошибка Шага 6: Менеджер памяти пуст или AllocMemory вернул false!", L"Отладка ВК", MB_OK | MB_ICONERROR);
    return false;
}

// 1. Поиск метода по его имени (русскому или английскому)
long CDeviceDriver::FindMethod(const wchar_t* wsMethodName)
{
    if (_wcsicmp(wsMethodName, L"ОткрытьПорт") == 0 || _wcsicmp(wsMethodName, L"OpenPort") == 0) return eMethOpenPort;
    else if (_wcsicmp(wsMethodName, L"ЗаписатьБайты") == 0 || _wcsicmp(wsMethodName, L"WriteBytes") == 0) return eMethWriteBytes;
    else if (_wcsicmp(wsMethodName, L"ПрочитатьБайты") == 0 || _wcsicmp(wsMethodName, L"ReadBytes") == 0) return eMethReadBytes;
    return -1; // Метод не найден
}

// 2. Возврат имени метода по его индексу (нужно для самой платформы 1С)
const WCHAR_T* CDeviceDriver::GetMethodName(long lMethodNum, long lMethodAlias)
{
    const wchar_t* wsCurrentName = nullptr;

    // 1. Сначала просто выбираем нужную константную строку
    if (lMethodNum == eMethOpenPort)
        wsCurrentName = (lMethodAlias == 0) ? L"OpenPort": L"ОткрытьПорт";
    else if (lMethodNum == eMethWriteBytes)
        wsCurrentName = (lMethodAlias == 0) ? L"WriteBytes": L"ЗаписатьБайты";
    else if (lMethodNum == eMethReadBytes)
        wsCurrentName = (lMethodAlias == 0) ? L"ReadBytes": L"ПрочитатьБайты";

    if (!wsCurrentName) return nullptr;

    // 2. Считаем размер в байтах, включая завершающий нуль (\0)
    size_t iActualSize = (wcslen(wsCurrentName) + 1) * sizeof(WCHAR_T);
    WCHAR_T* wsMethodName = nullptr;

    // 3. Выделяем память СТРОГО через менеджер памяти 1С
    if (m_pMemory)
    {
        if (m_pMemory->AllocMemory((void**)&wsMethodName, iActualSize))
        {
            // 4. Копируем константу в выделенный для 1С буфер
            memcpy(wsMethodName, wsCurrentName, iActualSize);
            return wsMethodName;
        }
    }

    return nullptr;
}

// 3. Указываем, сколько параметров принимает метод
long CDeviceDriver::GetNParams(const long lMethodNum)
{
    if (lMethodNum == eMethOpenPort) return 2;
    else if (lMethodNum == eMethWriteBytes) return 1; // Принимает HEX-строку команд
    else if (lMethodNum == eMethReadBytes) return 0;
    return 0;
}

// Возврат значений по умолчанию для параметров методов
bool ADDIN_API CDeviceDriver::GetParamDefValue(const long lMethodNum, const long lParamNum, tVariant* pvarParamDefValue)
{
    // У нашего метода ОткрытьПорт(Порт, Скорость) нет значений по умолчанию (например, Порт = "COM1")
    // Поэтому для любых индексов возвращаем false. 1С поймет, что все параметры обязательные.
    return false;
}

void CDeviceDriver::PollingLoop()
{
    // Настраиваем локаль внутри потока для корректного вывода отладки
    //std::wcout.imbue(std::locale("rus_rus.1251"));

    unsigned char rxBuffer[256] = { 0 };

    while (!m_stopThread)
    {
        DWORD bytesRead = 0;
        HANDLE hPort = INVALID_HANDLE_VALUE;

        // Защищаем обращение к дескриптору порта мьютексом
        {
            std::lock_guard<std::mutex> lock(m_portMutex);
            hPort = m_hCommPort;
        }

        if (hPort != INVALID_HANDLE_VALUE)
        {
            // Читаем из порта. Если данных нет, WinAPI выйдет по таймауту (у нас настроено 50 мс)
            if (ReadFile(hPort, rxBuffer, sizeof(rxBuffer), &bytesRead, NULL) && bytesRead > 0)
            {
                // Переводим байты в HEX-строку
                std::wstring hexData = BytesToHex(rxBuffer, bytesRead);

                // Выводим в консоль тестера для отладки
                std::wcout << L"[Поток ВК] Получены данные из порта: " << hexData << L"\n";

                // Передаем событие в 1С (или в наш тестер)
                if (m_pConnection)
                {
                    // Выделяем память под параметры события через менеджер 1С
                    wchar_t pSource[] = L"CCNetDriver";
                    wchar_t pEvent[] = L"DataReceived";

                    size_t dataSize = (hexData.length() + 1) * sizeof(wchar_t);
                    wchar_t* pData = nullptr;

                    if (m_pMemory && m_pMemory->AllocMemory((void**)&pData, dataSize)) {
                        wcscpy_s(pData, hexData.length() + 1, hexData.c_str());

                        // Генерируем Внешнее Событие!
                        // ВАЖНО: Память под pData платформа 1С освободит САМА после обработки события!
                        m_pConnection->ExternalEvent(pSource, pEvent, pData);
                    }
                }
            }
        }

        // Небольшая пауза, чтобы не перегружать процессор (polling-интервал)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    std::wcout << L"[Поток ВК] Фоновый поток успешно остановлен.\n";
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
    // Метод ОткрытьПорт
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

        if (success) {
            // Сбрасываем флаг остановки
            m_stopThread = false;
            // Запускаем фоновый поток, передавая указатель на текущий класс
            m_workerThread = std::thread(&CDeviceDriver::PollingLoop, this);
        }

        // Возвращаем результат типа Булево обратно в 1С / тестер
        pvarRetValue->vt = VTYPE_BOOL;
        pvarRetValue->bVal = success;
        return true;
    }
    // Метод ЗаписатьБайты
    else if (lMethodNum == eMethWriteBytes) {
        if (lSizeArray < 1) return false;
        if (m_hCommPort == INVALID_HANDLE_VALUE) {
            wprintf(L"[ВК] Ошибка: Порт не открыт!\n");
            pvarRetValue->vt = VTYPE_BOOL;
            pvarRetValue->bVal = false;
            return true;
        }

        // 1. Извлекаем HEX-строку из параметров 1С
        wchar_t* hexData = (wchar_t*)paParams[0].pwstrVal;
        std::wstring wsHex(hexData, paParams[0].wstrLen);

        // 2. Конвертируем её в бинарный массив
        std::vector<unsigned char> txBuffer = HexToBytes(wsHex);

        // 3. Отправляем байты в COM-порт через WinAPI
        std::lock_guard<std::mutex> lock(m_portMutex);
        DWORD bytesWritten = 0;
        bool writeSuccess = WriteFile(
            m_hCommPort,           // Дескриптор нашего порта
            txBuffer.data(),       // Указатель на массив байт
            (DWORD)txBuffer.size(),// Сколько байт отправить
            &bytesWritten,         // Сколько байт реально записалось
            NULL
        );

        // Проверяем, что отправились ВСЕ байты
        bool success = writeSuccess && (bytesWritten == txBuffer.size());

        // 4. Возвращаем результат Истина/Ложь в 1С
        pvarRetValue->vt = VTYPE_BOOL;
        pvarRetValue->bVal = success;
        return true;
    }
    // Метод ПрочитатьБайты 
    else if (lMethodNum == eMethReadBytes) {
        if (m_hCommPort == INVALID_HANDLE_VALUE) {
            pvarRetValue->vt = VTYPE_EMPTY;
            return false;
        }

        unsigned char rxBuffer[256] = { 0 };
        DWORD bytesRead = 0;

        // Читаем данные из порта (таймауты мы настроили при открытии)
        // Если данных в порту нет, функция завершится по таймауту (через 50-100 мс)
        ReadFile(m_hCommPort, rxBuffer, sizeof(rxBuffer), &bytesRead, NULL);

        //wprintf(L"Прочитано : %hs\n", rxBuffer);

        if (bytesRead > 0) {
            // Переводим прочитанные байты в HEX-строку (например, L"02030600C282")
            std::wstring hexResult = BytesToHex(rxBuffer, bytesRead);

            // Выделяем память под строку ОБЯЗАТЕЛЬНО через менеджер памяти 1С!
            unsigned long sizeInBytes = (hexResult.length() + 1) * sizeof(wchar_t);
            wchar_t* pPlatformStr = nullptr;

            if (m_pMemory && m_pMemory->AllocMemory((void**)&pPlatformStr, sizeInBytes)) {

                //wcscpy_s(pPlatformStr, hexResult.length() + 1, hexResult.c_str());

                // Возвращаем строку в 1С / Тестер
                pvarRetValue->vt = VTYPE_PWSTR;
                pvarRetValue->pwstrVal = pPlatformStr;
                pvarRetValue->wstrLen = (uint32_t)hexResult.length();
            }
        }
        else {
            // Если ничего не прочитали, возвращаем пустую строку
            pvarRetValue->vt = VTYPE_PWSTR;
            pvarRetValue->pwstrVal = nullptr;
            pvarRetValue->wstrLen = 0;
        }

        return true;
    }

    return false;
}

// --- Глобальные функции экспорта DLL ---

#include <windows.h>

// Глобальная переменная с именем класса (ВАЖНО: должна быть статическим массивом)
static const WCHAR_T* g_ExtensionClassName = (WCHAR_T*)L"DeviceLink";

extern "C" long __cdecl GetClassObject(const WCHAR_T* clsName, IComponentBase** pInterface)
{
    // Отладочное окно №1: вошли в функцию
    //::MessageBoxW(NULL, L"Шаг 1: Вошли в GetClassObject", L"Отладка ВК", MB_OK | MB_ICONINFORMATION);

    if (!pInterface) {
        ::MessageBoxW(NULL, L"Ошибка: pInterface равен NULL", L"Отладка ВК", MB_OK | MB_ICONERROR);
        return 0;
    }

    if (!*pInterface) {
        CDeviceDriver* pClass = new CDeviceDriver();
        *pInterface = static_cast<IComponentBase*>(pClass);

        // Отладочное окно №2: объект успешно создан в куче
        //wchar_t buf[64];
        //swprintf_s(buf, L"Шаг 2: Создан CDeviceDriver. Адрес: %ld", (long)*pInterface);
        //::MessageBoxW(NULL, buf, L"Отладка ВК", MB_OK | MB_ICONINFORMATION);

        return (long)*pInterface;
    }

    ::MessageBoxW(NULL, L"Шаг 2.1: *pInterface уже был заполнен", L"Отладка ВК", MB_OK | MB_ICONWARNING);
    return 0;
}

extern "C" long __cdecl DestroyObject(IComponentBase** pInterface)
{
    //::MessageBoxW(NULL, L"Вызван DestroyObject", L"Отладка ВК", MB_OK | MB_ICONINFORMATION);
    if (!pInterface || !*pInterface) return -1;

    delete (CDeviceDriver*)(*pInterface);
    *pInterface = nullptr;
    return 0;
}

extern "C" const WCHAR_T* __cdecl GetClassNames()
{
    // Отладочное окно №3: 1С запрашивает имена классов
    //::MessageBoxW(NULL, L"Шаг 3: 1С вызвала GetClassNames()", L"Отладка ВК", MB_OK | MB_ICONINFORMATION);

    return g_ExtensionClassName;
}

extern "C" AppCapabilities __cdecl SetPlatformCapabilities(const AppCapabilities capabilities)
{
    //::MessageBoxW(NULL, L"Шаг 4: 1С вызвала SetPlatformCapabilities()", L"Отладка ВК", MB_OK | MB_ICONINFORMATION);
    return capabilities;
}

// Для совместимости с Тонким клиентом последних версий
//extern "C" AppCapabilities __cdecl SetPlatformCapabilities(const AppCapabilities capabilities)
//{
//    return capabilities;
//}

void ADDIN_API CDeviceDriver::SetLocale(const WCHAR_T* loc) {}

//WCHAR_T* CDeviceDriver::W(const char16_t* str) const
//{
//    WCHAR_T* res = NULL;
//    size_t length = std::char_traits<char16_t>::length(str) + 1;
//    unsigned long size = length * sizeof(WCHAR_T);
//    if (!AllocMemory((void**)&res, size)) throw std::bad_alloc();
//    memcpy(res, str, size);
//    return res;
//}
