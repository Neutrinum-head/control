# NEPTUN SDK HANDBOOK №004B — FrameSync / OS time
v1.0, 29.11.2026. Апаратно підтверджено для P06-C-F1, n_261104, PRALINE. Доповнення до 004A, а не заміна історії.
## Еталон
P06CF1-HW-01: 22/22 PASS за протоколом оператора. Source 5ff0e8264bcc9537a8fc6905b0ca14119da26a71, CI https://github.com/Neutrinum-head/control/actions/runs/46311224151. F1 без RTC. P04 незмінний; 7834 main symbols, 1155 regression BL, 56 local /130 baseline relocations, 20 veneers.
## Результат
62 s; 4895 FrameSync; 244 UI snapshot requests; last/min/max 12/12/13 ms. Приблизно 79 msg/s і 3.94 requests/s; ACTIVE s=trunc(ms/1000). За одного snapshot t∈[62,63) s; приблизно 77.7–79.0 msg/s, 3.87–3.94 requests/s. Не ототожнювати з фізичним LCD FPS. 1 ms розмах не є RMS jitter; роздільність OS tick 1 ms, не точність еталонного годинника. Зовнішня похибка невідома.
## Перевірені принципи
1. Один MessageHandlerRegistration для DisplayFrameSync; повторна реєстрація одного ID викликає MsgDblReg. Останній член View відписується раніше за дочірні віджети; не реєструвати паралельні обробники.
2. Обробник у UI event loop: лічити події й обмежувати періодичне оновлення 250 ms, без blocking delay; START/STOP/RESET можуть викликати додаткові refresh поза періодичним лічильником.
3. chTimeNow() — системні тики, у pinned chconf CH_FREQUENCY=1000; uint32_t delta підтримує wrap при інтервалі менше повного циклу. Лічильники saturate; ACTIVE s усічено; для майбутніх вимірів зберігати точний elapsed_ms і N-1 інтервалів, а також зовнішній секундомір.
4. STOP заморожує показники, resume не включає паузу в active time, RESET зупиняє й очищує. EXIT під час RUNNING, 5 циклів та запуск Stopwatch після виходу — PASS, не доказ відсутності витоків.
5. RTC dependency isolation: P06-C firmware/M4 PASS, P04 FAIL через ELF symbol metadata; F1 RTC OFF повернув strict P04 PASS і HW PASS. Це підтверджує достатність вилучення RTC для цього коду, а не небезпечність RTC API. F2 має окремо дослідити повні імпорти/релокації та alias semantics; загального послаблення P04 не допускаємо.
## Джерела
https://github.com/portapack-mayhem/mayhem-firmware/blob/834076356ef40c1cd5160a920ce6d912e83db427/firmware/application/event_m0.cpp
https://github.com/portapack-mayhem/mayhem-firmware/blob/834076356ef40c1cd5160a920ce6d912e83db427/firmware/application/chconf.h
https://www.chibios.com/dokuwiki/doku.php?id=chibios:articles:virtual_timers (загальна модель часу; конфігурація pinned Mayhem пріоритетна)
