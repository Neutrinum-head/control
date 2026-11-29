# P06CF2-HW-01 — HARDWARE PASS 25/25
30.11.2026. Протокол оператора фізичного пристрою.
Mayhem n_261104 / 834076356ef40c1cd5160a920ce6d912e83db427 / PRALINE / GCC 9.2.1 / INFRA-01.
Source 2be8c23e38528dccebce4d7e2df2c211ed2100b1, blob 3ee3800f64da2c1c5bc969746e5a594e059c55f6.
PPMA neptun_event_lab_p06c_f2.ppma, 6936 Б. SHA-256 за раніше перевіреним релізом та P04: 1d1d4c37acc69620669fc623dca31395290f5ebd26a6ef20c28bf3d7de338ff9.
CI https://github.com/Neutrinum-head/control/actions/runs/46314574794 — ARM BUILD, IPA, inline scope, Firmware/M4, P04 PASS. 7834 symbols, 1155 regression BL, 48 local / 229 baseline relocations, 18 veneers.
Release https://drive.google.com/file/d/1rIu9TiyV4KOXKes94LP4lCZm61XYJgsL/view
Evidence https://drive.google.com/file/d/1zRPNZb_bb_khybVYh3jyU4m7gQMpLBAi/view

## Оригінальний протокол
[PASS] Вимкнути пристрій.

[PASS] Скопіювати neptun_event_lab_p06c_f2.ppma до /APPS.

[PASS] Увімкнути пристрій.

[PASS] Знайти NEPTUN P06C-F2 у меню Utilities.

[PASS] Запустити без Guru Meditation.

[PASS] Перевірити версію F2, нульові лічильники та стан STOPPED.

[PASS] Перевірити наявність лічильника RTC TICKS.

[PASS] Перевірити, що без START лічильники не змінюються.

[PASS] Натиснути START — стан RUNNING.

[PASS] Перевірити зростання ACTIVE s.

[PASS] Перевірити зростання FRAME MSG.

[PASS] Перевірити зростання RTC TICKS приблизно один раз на секунду.

[PASS] Перевірити зростання UI REFRESH.

[PASS] Перевірити LAST, MIN, MAX ms.

[PASS] Перевірити, що MIN ≤ LAST ≤ MAX.

[PASS] Провести вимірювання протягом 60 секунд за зовнішнім секундоміром.

[PASS] Натиснути STOP — усі показники зупиняються.

[PASS] Зачекати 10 секунд — включно з RTC TICKS усі показники незмінні.

[PASS] Повторно натиснути START — лічильники продовжують роботу без урахування паузи.

[PASS] Натиснути RESET — усі лічильники обнулено, стан STOPPED.

[PASS] Запустити вимірювання та натиснути EXIT під час RUNNING.

[PASS] Повторити запуск, START і EXIT п'ять разів без аварій.

[PASS] Перевірити штатний Stopwatch.

[PASS] Перевірити штатний MCU Temperature.

[PASS] Перевірити працездатність P05, P06-A-F3, P06-B-F1 та P06-C-F1.

Сирі спостереження: 63 / 4997 / 63 / 249 / 12 / 12 / 13 / 63.
ACTIVE s=63, FRAME MSG=4997, RTC TICKS=63, UI REFRESH=249, LAST/MIN/MAX=12/12/13 ms, зовнішній секундомір=63 s (за порядком полів).
## Аналіз
За відображеним часом F2: 79.32 FrameSync msg/s, 3.95 періодичних UI-запитів/с, 12.61 ms на повідомлення. F1: 78.95 msg/s, 3.94 requests/s, 12.67 ms; LAST/MIN/MAX також 12/12/13 ms. ACTIVE s усічено; за одного snapshot t∈[63,64) s, діапазон оцінки F2 78.08–79.32 msg/s, 3.89–3.95 requests/s. Діапазони F1 та F2 перекриваються. RTC, OS і зовнішній секундомір збігаються на рівні відображених цілих секунд, не доказ нульової похибки або частоти фізичного LCD. Розмах 1 ms не RMS jitter.
## Висновок
RTC-підписка, STOP/resume/RESET, п'ять виходів RUNNING та наступний запуск штатних Stopwatch/MCU Temperature — PASS. Strict P04 не послаблено. F2 підтверджує достатність локального max-inline-insns-size=128 разом із перевіреними IPA flags у цьому коді, а не універсальність параметра. Витоки/фрагментація, тривалий тест, оптимальність 128, апаратні таймери та точна похибка RTC не перевірені.
Наступний етап P06-D MEMORY LAB: read-only метрики heap, обмежені алокації з контрольованим звільненням, повторний запуск, оцінка фрагментації та low-memory policy без навмисного OOM. Спочатку аудит pinned API. Не змінювати firmware, робочі PPMA чи P04.
