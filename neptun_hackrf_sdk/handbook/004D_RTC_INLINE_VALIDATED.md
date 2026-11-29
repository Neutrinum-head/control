# NEPTUN SDK HANDBOOK №004D — RTC та локальний інлайнінг
v1.0, 30.11.2026. Апаратно підтверджено для P06-C-F2 на n_261104 / PRALINE. Доповнення до 004A/B/C, не заміна історії.
## Експеримент
P06-C: BUILD/Firmware/M4 PASS, strict P04 REJECT — зміна ELF-метаданих деструктора unique_ptr<Signal<>::CallbackEntry> без зміщення системного коду. F1 без RTC: strict P04 PASS, HW22/22. F2 відновив штатну RTC-підписку та додав лише до NEPTUN translation unit --param=max-inline-insns-size=128 при -Os і трьох перевірених IPA flags. Strict P04 PASS, HW25/25. 7834 системних символів, 1155 regression BL, 48 local /229 baseline relocations, 18 veneers. PPMA 6936 Б проти F1 3176 Б (різні функції; різницю не можна цілком приписати інлайнінгу).
## Правила
1. Підписка rtc_time::signal_tick_second += callback повертає SignalToken; зняти її у деструкторі через -= token. Не видаляти callback під час emit. FrameSync RAII останнім членом View; уникати дублювання Message::ID. Не змінювати RTC чи конфігурацію системи для читання подій.
2. GCC 9.2 max-inline-insns-size — межа евристики size-oriented inliner, а не число машинних інструкцій ARM. 128 — перевірена експериментальна величина для F2, не стандарт усіх застосунків. Спочатку штатні параметри та IPA isolation; додатковий інлайнінг тільки після аналізу ELF. Перевіряти compile_commands.json для всіх translation units. Не застосовувати глобально.
3. Наявність однакових байтів не дозволяє ігнорувати зміни symbol visibility, назви та типи. Зберігати суворий P04, firmware/M4 QA, регресійні BL і релокації. Не вводити загальні alias exceptions. F2 розв'язав відхилення без зміни валідатора.
4. STOP заморожує лічильники, але RTC handler лишається зареєстрованим до деструктора. Успішний вихід RUNNING 5 разів і штатні Stopwatch/MCU Temperature після нього підтверджують функціональний життєвий цикл, не відсутність витоків.
## Дані F2
63 active s; 4997 FrameSync; 63 RTC ticks; 249 UI requests; last/min/max 12/12/13 ms; зовнішній секундомір 63 s. Приблизно 79.32 msg/s, 3.95 requests/s, 12.61 ms/msg. Через усічений ACTIVE s, за одного snapshot t∈[63,64), приблизно 78.08–79.32 msg/s; діапазони F1/F2 перекриваються. Не FPS LCD; точність часу і jitter не калібровані. RTC ticks — отримані callback events, не незалежний вимір частоти кварцу. 
## Джерела
https://gcc.gnu.org/onlinedocs/gcc-9.2.0/gcc/Optimize-Options.html
https://github.com/portapack-mayhem/mayhem-firmware/blob/834076356ef40c1cd5160a920ce6d912e83db427/firmware/application/signal.hpp
https://github.com/Neutrinum-head/control/actions/runs/46314574794
Source 2be8c23e38528dccebce4d7e2df2c211ed2100b1; P06CF2-HW-01 — протокол оператора.
## Наступний етап
P06-D MEMORY LAB: read-only heap metrics, bounded allocations/free, repeated lifetimes, fragmentation; no deliberate exhaustion, firmware changes, or unbounded stress. Аудит API та еталонного ELF перед реалізацією.
