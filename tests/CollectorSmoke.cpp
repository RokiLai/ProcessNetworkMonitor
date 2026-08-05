#include "NetworkCollector.h"

#include <chrono>
#include <iostream>
#include <thread>

int wmain() {
    NetworkCollector collector;
    collector.Start();
    for (int second = 0; second < 10; ++second) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        for (const auto& rate : collector.TakeSnapshot()) {
            std::wcout << rate.name << L" pid=" << rate.pid
                       << L" up=" << rate.upload_bytes_per_second
                       << L" down=" << rate.download_bytes_per_second << L'\n';
        }
    }
    std::wcout << L"running=" << (collector.IsRunning() ? 1 : 0)
               << L" error=" << collector.LastError() << L'\n';
    collector.Stop();
    return collector.LastError() == ERROR_SUCCESS ? 0 : 1;
}
