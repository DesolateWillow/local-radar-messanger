# Документация проекта «Сетевой чат (ITTOP)»

## 1. Инструкция по сборке и запуску

### Поддерживаемая платформа и инструменты
- **ОС**: Windows 10 / Windows 11 (x64 или Win32).
- **Сетевой стек**: системная библиотека **Winsock2** (`WinSock2.h`, `WS2tcpip.h`, `Ws2_32.lib`).
- **IDE и компилятор**: Microsoft Visual Studio 2022 / 2026 (toolset `v145`, стандарт языка **C++20**, уровень предупреждений `/W4`, кодировка исходников `/utf-8`).

### Сборка из Visual Studio
1. Откройте файл решения `local-radar-messanger.slnx` (или проект `local-radar-messanger\local-radar-messanger.vcxproj`) в Visual Studio.
2. Выберите конфигурацию **Debug** (или **Release**) и платформу **x64**.
3. Нажмите **Сборка → Собрать решение** (`Ctrl+Shift+B`) или **Запуск без отладки** (`Ctrl+F5`).
4. Исполняемый файл появится в `x64\Debug\local-radar-messanger.exe` (или `x64\Release\local-radar-messanger.exe`).

### Аргументы запуска
```text
local-radar-messanger.exe [broadcast_ip]
```
- `broadcast_ip` — необязательный широковещательный IPv4-адрес подсети для рассылки UDP-маяков `HELLO`/`BYE`. По умолчанию используется `255.255.255.255`.
- Пример запуска для локальной подсети: `local-radar-messanger.exe 192.168.1.255`.
- Пример локального теста на одном ПК с заглушкой: `local-radar-messanger.exe 127.0.0.1`.

### Консольные команды
- `/list` — показать таблицу активных пользователей (`SENDER_ID | Ник | IP | секунд назад`).
- `/msg <SENDER_ID> <текст>` — отправить личное сообщение по TCP выбранному пользователю и дождаться `ACK`.
- `/exit` — отправить два UDP-пакета `BYE`, корректно остановить все потоки и завершить программу.

---

## 2. Архитектура и классы

Проект разделён на независимые модули в каталоге `src/`:

### `src/win_net.hpp` — инициализация Windows-сети
- `initConsoleUtf8()` — переключает ввод и вывод консоли Windows в UTF-8 (`SetConsoleCP(CP_UTF8)`, `SetConsoleOutputCP(CP_UTF8)`).
- **Класс `WsaSession`** (RAII, копирование и перемещение удалены):
  - Поля: `WSADATA ws_data_`, `bool initialized_`.
  - Конструктор `WsaSession()` — обнуляет `ws_data_` через `SecureZeroMemory`, вызывает `WSAStartup(MAKEWORD(2, 2), &ws_data_)`.
  - Деструктор `~WsaSession()` — вызывает `WSACleanup()`, если инициализация прошла успешно.
  - Метод `isOk()` — возвращает статус инициализации Winsock.

### `src/protocol.hpp`, `src/protocol.cpp` — единый протокол группы `ITTOP`
- Константы: `signature = "ITTOP"`, `version = "1"`, `default_port = 49500`, `max_packet_bytes = 1024`, `min_nick_codepoints = 2`, `max_nick_codepoints = 20`, `default_sender_id = "3317"`, `default_nickname = "desolate"`.
- Перечисления `Transport` (`Udp`, `Tcp`) и `PacketType` (`Hello`, `Bye`, `Msg`, `Ack`), структура `Packet { type, sender_id, nickname, payload }`.
- Функции валидации: `countUtf8Codepoints`, `isValidSenderId`, `isValidNickname`, `isValidMsgPayload`, `isTypeAllowed`.
- Функции сборки и разбора (без сетевых вызовов): `buildPacket`, `buildHello`, `buildBye`, `buildMsg`, `buildAck`, `parsePacket`.

### `src/peer_manager.hpp`, `src/peer_manager.cpp` — менеджер пиров
- Структура `PeerInfo`: `nickname`, `ip`, `last_seen` (`std::chrono::steady_clock::time_point`).
- **Класс `PeerManager`**:
  - Поля: `std::unordered_map<std::string, PeerInfo> peers_`, `mutable std::mutex mutex_`.
  - Методы:
    - `upsert(sender_id, nickname, ip)` — добавляет или обновляет участника и время `last_seen`.
    - `remove(sender_id)` — удаляет участника (при получении `BYE`).
    - `removeExpired(timeout)` — удаляет участников, от которых не приходили UDP-пакеты дольше `timeout` (10 секунд).
    - `find(sender_id)` — потокобезопасно возвращает копию `PeerInfo` (или `std::nullopt`).
    - `listPeers()` — возвращает отсортированную по `sender_id` копию списка активных участников.

### `src/udp_socket.hpp`, `src/udp_socket.cpp` — UDP-транспорт
- **Класс `UdpSocket`** (RAII, копирование и перемещение удалены):
  - Поле: `SOCKET sock_` (по умолчанию `INVALID_SOCKET`).
  - Методы:
    - `openBroadcaster()` — создаёт `SOCK_DGRAM` и включает опцию `SO_BROADCAST`.
    - `openListener(port, recv_timeout_ms = 500)` — создаёт `SOCK_DGRAM`, включает `SO_REUSEADDR`, задаёт таймаут приёма `SO_RCVTIMEO`, привязывает сокет к `INADDR_ANY:port`.
    - `sendTo(ip, port, data)` — отправляет датаграмму через `sendto`.
    - `recvFrom(out_data, out_ip, max_bytes)` — принимает датаграмму в буфер `max_bytes + 1` байт, отбрасывает слишком длинные пакеты (`> 1024` или `WSAEMSGSIZE`), извлекает IPv4 отправителя из `sockaddr_in` через `inet_ntop`.
    - `close()` и деструктор `~UdpSocket()` — закрывают сокет через `closesocket`.

### `src/tcp_server.hpp`, `src/tcp_server.cpp` — приём личных сообщений
- **Класс `TcpServer`** (RAII, копирование и перемещение удалены):
  - Поля: `SOCKET listen_sock_`, `std::string my_id_`, `std::string my_nick_`, `std::mutex& cout_mutex_`.
  - Методы:
    - `start(port)` — создаёт `SOCK_STREAM`, включает `SO_REUSEADDR`, привязывает к `INADDR_ANY:port` и переводит в режим `listen(SOMAXCONN)`.
    - `run(stop)` — цикл ожидания входящих подключений с `select` (таймаут 500 мс) и `accept`.
    - `handleClient(client_sock, client_ip)` — оборачивает клиентский сокет в локальный RAII `ClientSocketGuard`, задаёт `SO_RCVTIMEO`/`SO_SNDTIMEO = 3000 мс`, читает строку до `\n` с лимитом 1024 байта, проверяет пакет `MSG`, печатает его под `cout_mutex_` и отправляет `ITTOP|1|ACK|3317|desolate|\n`.
    - `close()` и деструктор `~TcpServer()` — закрывают слушающий сокет.

### `src/tcp_client.hpp`, `src/tcp_client.cpp` — отправка личных сообщений
- Структура `SendResult { bool delivered; std::string reason; }`.
- **Класс `TcpClient`** (RAII, копирование и перемещение удалены):
  - Поле: `SOCKET sock_`.
  - Методы:
    - `sendMessage(ip, port, packet_data, timeout_ms = 3000)` — подключается к получателю с таймаутом (неблокирующий `connect` + `select` + проверка `SO_ERROR`), устанавливает таймауты чтения/записи 3 с, отправляет `MSG`, ждёт и валидирует ответ `ACK`, возвращает результат доставки.
    - `close()` и деструктор `~TcpClient()` — освобождают сокет.

---

## 3. Применённые приёмы программирования

### RAII для Winsock и сокетов
- `WsaSession` гарантирует однократный вызов `WSAStartup` и парный `WSACleanup()` при выходе из `main()`.
- `UdpSocket`, `TcpServer`, `TcpClient` и локальный `ClientSocketGuard` закрывают дескриптор `SOCKET` в деструкторе при любом выходе (штатный возврат или ошибка). Копирование и перемещение у всех обёрток удалены (`= delete`), чтобы исключить двойное закрытие одного сокета.

### Синхронизация потоков через `std::mutex` и `std::lock_guard`
- Доступ к таблице пиров защищён `PeerManager::mutex_`; методы `find()` и `listPeers()` возвращают копию данных и освобождают мьютекс до сетевых вызовов или вывода в консоль.
- Вывод в `std::cout` из потока `main` и потока `TcpServer` синхронизирован общим `cout_mutex` через `std::lock_guard`.
- Такой порядок исключает взаимную блокировку (deadlock): `mutex_` и `cout_mutex` никогда не захватываются одновременно в разном порядке.

### Парсинг и валидация без исключений
- Все функции модуля `protocol` помечены `noexcept` и возвращают `std::optional`.
- При разборе входящей строки сначала проверяются длина (`1..1024` байт), отсутствие `\0`, завершающий `\n` (только для TCP) и отсутствие лишних `\r`/`\n`.
- Строка делится ровно по **первым пяти** разделителям `|` (`ITTOP|1|TYPE|SENDER_ID|NICKNAME|PAYLOAD`), благодаря чему символ `|` внутри текста `MSG` не искажает сообщение.
- Ник проверяется подсчётом кодовых точек UTF-8 (`2..20`), а не байтов, с отбрасыванием некорректных UTF-8 последовательностей.

### Разблокировка `recvfrom` и `accept` при выходе
- На сокете `UdpListener` установлен `SO_RCVTIMEO = 500` мс: при отсутствии пакетов `recvfrom` просыпается каждые 0.5 с, очищает устаревших пиров (`> 10` с) и проверяет `stop.load()`.
- В `TcpServer::run` перед `accept` вызывается `select` с таймаутом `500` мс, поэтому поток не застревает в вечном `accept` при завершении.
- В `UdpBroadcaster` пауза в 3 с разбита на интервалы по 100 мс с проверкой `stop`.
- При `/exit` сокеты из других потоков не закрываются; `main` выставляет `stop = true` и дожидается завершения всех 3 фоновых потоков через `.join()`.

---

## 4. Схема взаимодействия потоков и протоколов

В процессе работают **4 потока**:
1. **`main`** — читает команды пользователя (`/list`, `/msg`, `/exit`), инициирует отправку TCP-сообщений через `TcpClient`.
2. **`broadcaster_thread`** (`UdpBroadcaster`) — каждые 3 с шлёт `ITTOP|1|HELLO|3317|desolate|` на `<broadcast>:49500`; при остановке шлёт `BYE` дважды.
3. **`listener_thread`** (`UdpListener`) — слушает `49500/UDP` с таймаутом 500 мс, отсекает свой `SENDER_ID`, обновляет `PeerManager` и удаляет неактивных пиров старше 10 с.
4. **`server_thread`** (`TcpServer`) — слушает `49500/TCP` через `select` + `accept`, передаёт клиента в `handleClient`, печатает `MSG` и отвечает `ACK`.

```mermaid
sequenceDiagram
    participant U as Поток UdpBroadcaster (A)
    participant L as Поток UdpListener (B)
    participant PM as PeerManager (B)
    participant M as Поток main (B)
    participant C as TcpClient (B)
    participant S as Поток TcpServer (A)

    loop Каждые 3 секунды
        U->>L: UDP 49500: ITTOP|1|HELLO|1206|Petr|
        L->>PM: upsert("1206", "Petr", ip_from_recvfrom)
    end

    M->>PM: find("1206") -> копия PeerInfo
    M->>C: /msg 1206 Привет!
    C->>S: TCP 49500: SYN -> SYN,ACK -> ACK
    C->>S: ITTOP|1|MSG|3317|desolate|Привет!\n
    S->>S: handleClient(): вывод в консоль под cout_mutex
    S-->>C: ITTOP|1|ACK|1206|Petr|\n
    C-->>M: Вывод: доставлено
```

---

## 5. Использованные инструменты
- **IDE и компилятор**: Microsoft Visual Studio (MSBuild, компилятор MSVC, стандарт C++20).
- **Сетевой API**: Windows Sockets 2 (Winsock2, `Ws2_32.lib`).
- **Тестирование и отладка**: Python 3 (`socket`, `threading`) для имитации соседа (`tests/peer_stub.py`) и тестирования устойчивости (`tests/robustness.py`), Wireshark, отладчик Visual Studio и Diagnostic Tools.
- **Контроль версий**: Git.
