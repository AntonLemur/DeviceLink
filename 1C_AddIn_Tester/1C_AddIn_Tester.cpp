// 1C_AddIn_Tester.cpp : Этот файл содержит функцию "main". Здесь начинается и заканчивается выполнение программы.
//
#define ADDIN_API __stdcall  // Важно! Принудительно говорим тестеру, что методы ВК будут __stdcall

#include <iostream>
#include <windows.h>
#include "ComponentBase.h"
#include "AddInDefBase.h"
#include "IMemoryManager.h"

// 1. Имитируем менеджер памяти 1С
class MockMemoryManager : public IMemoryManager {
public:
    virtual bool ADDIN_API AllocMemory(void** pMemory, unsigned long ulCount) override {
        *pMemory = malloc(ulCount);
        return *pMemory != nullptr;
    }
    virtual void ADDIN_API FreeMemory(void** pMemory) override {
        if (*pMemory) {
            free(*pMemory);
            *pMemory = nullptr;
        }
    }
};

// 2. Имитируем соединение с 1С
class MockConnection : public IAddInDefBase {
private:
    MockMemoryManager m_memManager;
public:
    virtual bool ADDIN_API AddError(unsigned short wCode, const WCHAR_T* source, const WCHAR_T* desc, long scode) override {
        wprintf(L"[1C Ошибка] %s: %s\n", source, desc);
        return true;
    }

    virtual bool ADDIN_API Read(WCHAR_T* wszPropName, tVariant* pVal, long* pErrCode, WCHAR_T** errDescriptor) override { return false; }
    virtual bool ADDIN_API Write(WCHAR_T* wszPropName, tVariant* pVal) override { return false; }
    virtual bool ADDIN_API RegisterProfileAs(WCHAR_T* wszProfileName) override { return true; }
    virtual long ADDIN_API GetEventBufferDepth() override { return 10; }
    virtual bool ADDIN_API SetEventBufferDepth(long lDepth) override { return true; }

    // Сюда наша компонента будет слать события (например, "Купюра принята")
    virtual bool ADDIN_API ExternalEvent(WCHAR_T* source, WCHAR_T* message, WCHAR_T* data) override {
        wprintf(L"\n[ВнешнееСобытие 1С] Источник: %s | Событие: %s | Данные: %s\n", source, message, data);
        return true;
    }

    // Очистка буфера событий 1С
    virtual void ADDIN_API CleanEventBuffer() override {}

    // Установка текста в строку состояния 1С
    virtual bool ADDIN_API SetStatusLine(WCHAR_T* wszStatusLine) override {
        wprintf(L"[1C Строка Состояния] %s\n", wszStatusLine);
        return true;
    }

    // Сброс строки состояния
    virtual void ADDIN_API ResetStatusLine() override {}

    // Это НЕ виртуальный метод. Нужен только тестеру, чтобы вытащить ссылку на память
    IMemoryManager* GetMemoryManager() { return &m_memManager; }
};

// Сигнатура главной функции Native API DLL
typedef long(__cdecl* GetClassObjectFunc)(const wchar_t*, IComponentBase**);

int main()
{
    // Настраивает консоль на корректный вывод широких строк (wprintf и wcout)
    setlocale(LC_ALL, "Russian");

    std::cout << "=== Запуск эмулятора 1С для теста ВК ===\n";

    // Укажите путь к вашей скомпилированной DLL (сделаем её на следующем шаге)
    LPCWSTR dllPath = L"DeviceLink.dll";
    HMODULE hLib = LoadLibraryW(dllPath);

    if (!hLib) {
        std::cout << "Ошибка: Не удалось загрузить DLL компоненты!\n";
        return 1;
    }

    GetClassObjectFunc GetClassObject = (GetClassObjectFunc)GetProcAddress(hLib, "GetClassObject");
    if (!GetClassObject) {
        std::cout << "Ошибка: Функция GetClassObject не найдена в DLL!\n";
        FreeLibrary(hLib);
        return 1;
    }

    IComponentBase* pExtension = nullptr;
    // Запрашиваем создание объекта компоненты
    long res = GetClassObject(L"DeviceLink", &pExtension);

    if (res != 0 && pExtension) {
        std::cout << "Компонента успешно создана в памяти.\n";

        MockConnection* pConn = new MockConnection();

        // 3. ПЕРЕДАЕМ менеджер памяти в ВК (вызывается метод setMemManager вашей библиотеки!)
        if (pExtension->setMemManager(pConn->GetMemoryManager())) {
            std::cout << "[Тестер] Менеджер памяти успешно передан в ВК.\n";

            // Инициализируем компоненту, передавая ей "указатель на 1С"
            if (pExtension->Init(pConn)) {
                std::cout << "Компонента успешно инициализирована (Init = true).\n";

                // --- ТУТ БУДУТ НАШИ ТЕСТЫ ВЫЗОВА МЕТОДОВ ДРАЙВЕРА ---
                // 1. Приводим указатель к интерфейсу работы с языком (ILanguageExtenderBase)
                ILanguageExtenderBase* pLang = (ILanguageExtenderBase*)pExtension;
                long openMethNum = pLang->FindMethod((WCHAR_T*)L"ОткрытьПорт");
                if (openMethNum != -1) {
                    std::cout << "Метод 'ОткрытьПорт' найден.\n";

                    // 2. Готовим массив для двух входных параметров
                    tVariant params[2];

                    // --- ПАРАМЕТР 1: Имя порта (строка) ---
                    wchar_t portName[] = L"COM3";
                    params[0].vt = VTYPE_PWSTR;        // Говорим 1С, что внутри строка wchar_t*
                    params[0].pwstrVal = (uint16_t*)portName;     // Записываем указатель на строку
                    params[0].wstrLen = (uint32_t)wcslen(portName); // Указываем длину строки

                    // --- ПАРАМЕТР 2: Скорость (целое число) ---
                    params[1].vt = VTYPE_I4;           // Говорим 1С, что внутри 4-байтовое целое число
                    params[1].lVal = 9600;             // Записываем саму скорость

                    // 3. Готовим переменную для возвращаемого значения (Истина/Ложь от ВК)
                    tVariant retVal;
                    retVal.vt = VTYPE_EMPTY;           // Изначально она пустая

                    // 4. Вызываем метод (openMethNum - это индекс метода eMethOpenPort, params - массив, 2 - размер массива)
                    if (pLang->CallAsFunc(openMethNum, &retVal, params, 2)) {
                        // Проверяем, что ВК вернула булево значение
                        if (retVal.vt == VTYPE_BOOL) {
                            std::cout << "[Тестер] Метод выполнен. Результат открытия: "
                                << (retVal.bVal ? "УСПЕХ" : "ОШИБКА") << "\n";
                        }
                    }
                    else {
                        std::cout << "[Тестер] Ошибка: Метод CallAsFunc вернул false (сбой вызова).\n";
                    }
                }

                // Переходим к тесту отправки байт
                long writeMethNum = pLang->FindMethod((WCHAR_T*)L"ЗаписатьБайты");
                if (writeMethNum != -1) {
                    std::cout << "Метод 'ЗаписатьБайты' найден.\n";

                    // Готовим параметр — HEX-строку команды CCNet POLL
                    wchar_t hexCmd[] = L"02030633DA81";

                    tVariant writeParams[1];
                    writeParams[0].vt = VTYPE_PWSTR;
                    writeParams[0].pwstrVal = (uint16_t*)hexCmd;
                    writeParams[0].wstrLen = (uint32_t)wcslen(hexCmd);

                    tVariant writeRet;
                    writeRet.vt = VTYPE_EMPTY;

                    // Вызываем метод ВК
                    if (pLang->CallAsFunc(writeMethNum, &writeRet, writeParams, 1)) {
                        if (writeRet.vt == VTYPE_BOOL && writeRet.bVal) {
                            std::cout << "[Тестер] Байты успешно отправлены в порт!\n";
                        }
                        else {
                            std::cout << "[Тестер] Ошибка при отправке байт в порт.\n";
                        }
                    }
                }

                //long readMethNum = pLang->FindMethod((WCHAR_T*)L"ПрочитатьБайты");
                //if (readMethNum != -1) {
                //    std::cout << "[Тестер] Ожидание ответа от устройства (5 секунд)...\n";
                //    std::cout << "-> СЕЙЧАС ОТПРАВЬТЕ ОТВЕТ ИЗ ТЕРМИНАЛА В ПОРТ COM4 <-\n";

                //    // Сделаем простой цикл ожидания ответа (имитируем ручной поллинг)
                //    for (int i = 0; i < 50; ++i) {
                //        tVariant readRet;
                //        readRet.vt = VTYPE_EMPTY;

                //        if (pLang->CallAsFunc(readMethNum, &readRet, nullptr, 0)) {
                //            if (readRet.vt == VTYPE_PWSTR && readRet.wstrLen > 0) {
                //                wchar_t* response = (wchar_t*)readRet.pwstrVal;
                //                std::wcout << L"[Тестер] Получен ответ от ВК: " << response << L"\n";

                //                // Освобождаем память, которую выделила ВК через менеджер памяти 1С
                //                pConn->GetMemoryManager()->FreeMemory((void**)&readRet.pwstrVal);
                //                break;
                //            }
                //        }
                //        Sleep(100); // Ждем 100 мс перед следующей попыткой
                //    }
                //}

                std::cout << "Нажмите Enter для завершения работы...\n";
                std::cin.get();

                pExtension->Done(); // Завершаем работу компоненты
            }
            else {
                std::cout << "Ошибка: Метод Init вернул false.\n";
            }
        }
        else
            std::cout << "[Тестер] Память не выделена.\n";

        delete pConn;
    }
    else {
        std::cout << "Ошибка: GetClassObject вернул код " << res << "\n";
    }

    FreeLibrary(hLib);
    std::cout << "Библиотека выгружена.\n";
    return 0;
}

// Запуск программы: CTRL+F5 или меню "Отладка" > "Запуск без отладки"
// Отладка программы: F5 или меню "Отладка" > "Запустить отладку"

// Советы по началу работы 
//   1. В окне обозревателя решений можно добавлять файлы и управлять ими.
//   2. В окне Team Explorer можно подключиться к системе управления версиями.
//   3. В окне "Выходные данные" можно просматривать выходные данные сборки и другие сообщения.
//   4. В окне "Список ошибок" можно просматривать ошибки.
//   5. Последовательно выберите пункты меню "Проект" > "Добавить новый элемент", чтобы создать файлы кода, или "Проект" > "Добавить существующий элемент", чтобы добавить в проект существующие файлы кода.
//   6. Чтобы снова открыть этот проект позже, выберите пункты меню "Файл" > "Открыть" > "Проект" и выберите SLN-файл.
