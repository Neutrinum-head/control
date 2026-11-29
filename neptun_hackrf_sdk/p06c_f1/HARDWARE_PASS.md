# P06CF1-HW-01 — HARDWARE PASS 22/22
Дата: 29.11.2026. Протокол оператора фізичного пристрою, не незалежний лабораторний тест.
Mayhem n_261104 / 834076356ef40c1cd5160a920ce6d912e83db427 / PRALINE / GCC 9.2.1 / INFRA-01.
Source commit: 5ff0e8264bcc9537a8fc6905b0ca14119da26a71; source blob 8ce1290ede6ba0a340e03d67f66b3220a01aeba3.
PPMA: neptun_event_lab_p06c_f1.ppma, 3176 Б; SHA-256 за попереднім перевіреним релізом та P04: de7ce54a43f84f36c674b4e5a551a340152083df5a47a44f453688877145f4a4.
CI: https://github.com/Neutrinum-head/control/actions/runs/46311224151 — BUILD/IPA/Firmware/M4/P04 PASS. 7834 symbols, 1155 regression BL, 56 local / 130 baseline relocations, 20 veneers.
Release: https://drive.google.com/file/d/1LbTfB6rUZzHMC-5ZszIWCjksvNPjGnAE/view
Evidence: https://drive.google.com/file/d/1WZhuyJTyY0bPcK8tVuITQQ7gxDtGGFRg/view

## Протокол (усі 22 PASS)
[PASS] Вимкнути пристрій.

[PASS] Скопіювати neptun_event_lab_p06c_f1.ppma до /APPS.

[PASS] Увімкнути пристрій.

[PASS] Знайти NEPTUN P06C-F1 у меню Utilities.

[PASS] Запустити без Guru Meditation.

[PASS] Перевірити версію F1, нульові лічильники та стан STOPPED.

[PASS] Перевірити, що без START лічильники не змінюються.

[PASS] Натиснути START — стан RUNNING.

[PASS] Перевірити зростання ACTIVE s.

[PASS] Перевірити зростання FRAME MSG.

[PASS] Перевірити зростання UI REFRESH.

[PASS] Перевірити відображення LAST, MIN, MAX ms.

[PASS] Перевірити, що MIN ≤ LAST ≤ MAX.

[PASS] Порівняти ACTIVE s із зовнішнім секундоміром протягом 60 секунд.

[PASS] Натиснути STOP — усі показники зупиняються.

[PASS] Зачекати 10 секунд — показники незмінні.

[PASS] Повторно натиснути START — вимірювання продовжується без урахування паузи.

[PASS] Натиснути RESET — лічильники обнулено, стан STOPPED.

[PASS] Запустити вимірювання та натиснути EXIT під час RUNNING.

[PASS] Повторити запуск, START і EXIT п'ять разів без аварій.

[PASS] Перевірити штатний Stopwatch після виходу з EVENT LAB.

[PASS] Перевірити працездатність P05, P06-A-F3 та P06-B-F1.

Сирі спостереження в порядку полів: 62 / 4895 / 244 / 12 / 12 / 13.
ACTIVE s=62; FRAME MSG=4895; UI REFRESH=244; LAST/MIN/MAX=12/12/13 ms.
За відображеним часом: 4895/62=78.95 повідомлень/с; 244/62=3.94 періодичних UI-запитів/с; 1000*62/4895=12.67 ms (наближення). Якщо всі лічильники з одного snapshot, ACTIVE s є усіченим цілим: 62 ≤ t < 63, тому приблизно 77.7–79.0 msg/s і 3.87–3.94 requests/s; 12.67–12.87 ms на повідомлення. Окремі виміри між подіями 12–13 ms, розмах 1 ms; це не RMS jitter, не фізичний FPS і не незалежна метрологічна оцінка точності. 60 s за секундоміром позначено PASS оператором, але точний зовнішній час та похибка не записані. 
F1 підтвердив працездатність FrameSync і RAII при п'яти виходах RUNNING; RTC OFF. Витоки, довготривала робота, апаратні таймери та RTC не перевірені.
Наступний крок: окремий F2 для RTC; не послаблювати P04 глобально, перевірити імпорти та семантику alias, за потреби зберегти F1 і окремий дослідницький валідатор. Не змінювати робочі PPMA або firmware.
