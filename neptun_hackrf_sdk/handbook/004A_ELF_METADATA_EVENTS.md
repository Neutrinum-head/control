# NEPTUN SDK HANDBOOK №004A — ELF metadata та системні події
Версія 0.1 (дослідницька), 29.11.2026. Не є апаратно підтвердженим стандартом.
## Еталон
Mayhem n_261104 / 834076356ef40c1cd5160a920ce6d912e83db427 / PRALINE / ARM GCC 9.2.1. Робочі P05, P06-A-F3, P06-B-F1 залишаються незмінними.
## Три механізми відхилення ABI
1. P06-A-F2: клон std::string .constprop у main .text (+80 Б). Локальні -fno-ipa-cp -fno-ipa-sra -fno-partial-inlining; F3 HARDWARE PASS 22/22.
2. P06-B: новий Widget::size() у main .text (+16 Б). F1 використовує screen_rect() та Rect, HARDWARE PASS 19/19.
3. P06-C: BUILD/IPA/Firmware/M4 PASS, P04 FAIL. Попередній ELF-аналіз: нульове збільшення .text, однакові адреси та машинні байти після дозволеної нормалізації, зміна видимості HIDDEN→DEFAULT та імені D2 (.lto_priv.0) деструктора unique_ptr<Signal<>::CallbackEntry>, Thumb 0x85605, 26 Б. Два виклики з PPMA. Повний аудит імпортів не завершився. Це не доказ безпечності PPMA.
## Правила діагностики
Розділяти зміни байтів, адрес/розмірів, символів та релокацій. Зберігати raw readelf -sW/-SW/-rW, MAP та ELF еталона і кандидата; перевіряти SHA-256 еталона. Не ігнорувати HIDDEN/DEFAULT або суфікси LTO глобально. D1 (complete-object) та D2 (base-object) мають різну семантику; одна адреса сама по собі не доводить взаємозамінність. Якщо розглядаємо точкову еквівалентність, окремо довести ідентичність секцій, інструкцій, Thumb-адрес, типу/розміру, усіх локальних і системних релокацій та відсутність inbound refs; негативні тести й незалежний аудит до будь-якого нового валідатора. Чинний P04 лишається суворим.
## Події
EventDispatcher має один slot на Message::ID, дубль викликає MsgDblReg. FrameSync реєструвати один раз через MessageHandlerRegistration; останній член View знищується до дочірніх віджетів. RTC Signal використовує token та std::list/unique_ptr; відписуватися у деструкторі, не видаляти callback під час emit. ChibiOS 1000 Hz, uint32_t: unsigned delta підтримує перехід через нуль за інтервалу меншого ніж повний wrap. FrameSync count не є виміром фізичного FPS. 250 ms — обмеження періодичних UI-запитів, не гарантований період.
## F1
Контроль без RTC: залишити FrameSync, системний час і керування. RTC OFF / F1 явно показує відсутність RTC-вимірювання. BUILD/STATIC/HARDWARE F1 ще не підтверджено. Якщо P04 PASS, перевірити START/STOP/RESET, паузу, час за зовнішнім секундоміром, вихід під час RUNNING, 5 повторів, регресію Stopwatch. RTC F2 — окреме дослідження. Не змінювати прошивку пристрою.
## Джерела
- https://itanium-cxx-abi.github.io/cxx-abi/abi.html (D1/D2)
- https://gabi.xinuos.com/v42/elf/05-symtab.html (symbol visibility)
- https://github.com/portapack-mayhem/mayhem-firmware/blob/834076356ef40c1cd5160a920ce6d912e83db427/firmware/application/event_m0.cpp
- https://github.com/portapack-mayhem/mayhem-firmware/blob/834076356ef40c1cd5160a920ce6d912e83db427/firmware/application/signal.hpp
- https://github.com/Neutrinum-head/control/actions/runs/46309726602
- https://drive.google.com/file/d/1YY1Q1F2uejG8f5z9KApwwFFkCo0X-Jnl/view
