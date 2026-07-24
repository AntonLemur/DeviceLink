#pragma once
#include "ComponentBase.h"
#include "AddInDefBase.h"
#include "IMemoryManager.h"
#include <string>
#include <thread>
#include <atomic>
#include <mutex>

// Список всех методов нашей компоненты (по индексам)
enum Methods {
    eMethOpenPort = 0,
    eMethWriteBytes,
    eMethReadBytes,
    eMethLast // Хранитель общего количества методов
};

class CDeviceDriver : public IComponentBase
{
private:
    IAddInDefBase* m_pConnection; // Указатель на окружение 1С
    IMemoryManager* m_pMemory;    // Указатель на менеджер памяти 1С
    // Новое: Дескриптор открытого COM-порта
    HANDLE         m_hCommPort;

    // --- НОВОЕ: Многопоточность ---
    std::thread       m_workerThread;    // Объект самого потока
    std::atomic<bool> m_stopThread;      // Флаг для безопасной остановки
    std::mutex        m_portMutex;       // Мьютекс для защиты COM-порта

    // Функция, которая будет выполняться внутри потока
    void PollingLoop();
//protected:
//    WCHAR_T* W(const char16_t* str) const;

public:
    CDeviceDriver();
    virtual ~CDeviceDriver();

    // --- Интерфейс IInitDoneBase ---
    virtual bool ADDIN_API Init(void* pConnection) override;
    virtual void ADDIN_API Done() override;
    virtual long ADDIN_API GetInfo() override;
    // Переопределяем setMemManager (сохраняем указатель на память, если он пришел)
    virtual bool ADDIN_API setMemManager(void* mem) override {
        //return m_iMemory = static_cast<IMemoryManager*>(memory);

        return m_pMemory = static_cast<IMemoryManager*>(mem);

        // Выводим отладку
        //wchar_t buf[256];
        //wsprintfW(buf, L"Шаг 4: Менеджер памяти получен: %p. Возвращаем ИСТИНУ.", mem);
        //::MessageBoxW(NULL, buf, L"Отладка ВК", MB_OK);

        // Принудительно возвращаем true. 
        // Если компилятор капризничает, можно написать return true; 
        // но убедитесь, что в CDeviceDriver.h тип возвращаемого значения совпадает с ComponentBase.h!
        //return true;

        //return m_pMemory != nullptr;
    }

    // --- Интерфейс LanguageExtenderBase (Заглушки для компиляции) ---
    virtual bool ADDIN_API RegisterExtensionAs(wchar_t** wsExtensionName) override;
    virtual long ADDIN_API GetNProps() override { 
        return 0; 
    }
    virtual long ADDIN_API FindProp(const wchar_t* wsPropName) override { return -1; }
    virtual const wchar_t* ADDIN_API GetPropName(long lPropNum, long lPropAlias) override { return nullptr; }
    virtual bool ADDIN_API GetPropVal(const long lPropNum, tVariant* pvarPropVal) override { return false; }
    virtual bool ADDIN_API SetPropVal(const long lPropNum, tVariant* varPropVal) override { return false; }
    // Переопределяем IsPropReadable (так как свойств нет, всегда false)
    virtual bool ADDIN_API IsPropReadable(const long lPropNum) override { return false; }
    virtual bool ADDIN_API IsPropWritable(const long lPropNum) override { return false; }
    virtual long ADDIN_API GetNMethods() override {
        return eMethLast; 
    } // Теперь 1С знает, сколько у нас методов
    virtual long ADDIN_API FindMethod(const wchar_t* wsMethodName) override;
    virtual const wchar_t* ADDIN_API GetMethodName(long lMethodNum, long lMethodAlias) override;
    virtual long ADDIN_API GetNParams(const long lMethodNum) override;
    virtual bool ADDIN_API GetParamDefValue(const long lMethodNum, const long lParamNum, tVariant* pvarParamDefValue) override;
    virtual bool ADDIN_API HasRetVal(const long lMethodNum) override { return true; } // Метод возвращает результат
    virtual bool ADDIN_API CallAsProc(const long lMethodNum, tVariant* paParams, const long lSizeArray) override;
    virtual bool ADDIN_API CallAsFunc(const long lMethodNum, tVariant* pvarRetValue, tVariant* paParams, const long lSizeArray) override;
    // --- Добавляем из LocaleBase ---
    virtual void ADDIN_API SetLocale(const WCHAR_T* loc) override;
};

