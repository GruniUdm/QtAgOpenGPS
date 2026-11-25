# Список заданий (Jobs) на поле — план

Дата: 2026-11-24
Референс: `/home/dim/qtaog/AgOpenWeb-develop` (`Shared/AgOpenWeb.Models/Job/Job.cs`,
`Plans/Completed/FIELDS_AND_JOBS_PLAN.md`, `StartWorkSessionDialogViewModel.cs`).

## Статус: ✅ РЕАЛИЗОВАНО (2026-11-24)

Все шаги выполнены и проверены:
- **Схема** ✅ — таблица `jobs`, `job_id` в patches/contours/recpaths/yield_records
  (ALTER-миграция для существующих БД; индексы по job_id создаются после ALTER).
- **FieldStore** ✅ — Job CRUD (`createJob/jobsForField/jobById/updateJob/
  deleteJob/lastJob/ensureDefaultJob`), per-job API по jobId.
- **Юнит-тесты** ✅ — `testJobs`: CRUD, изоляция покрытия двух заданий,
  clearCoverage per-job, cascade, ensureDefaultJob (орфанные патчи → imported
  задание, идемпотентность). `ctest` 2/2 Passed.
- **FormGPS** ✅ — `m_storeJobId`, `storeStartNewJob/storeResumeJob/storeCloseJob`,
  per-job load/save, автосейв покрытия по jobId (elevation — field-level),
  `FileOpenField(name, flags, jobId)` (-2=авто lastJob, -1=field-only).
  **End-to-end на реальном поле «Big»: миграция 2934 патчей в задание,
  загрузка покрытия, площадь 522 га, при закрытии status=done + площадь.**
- **UI** ✅ — `qml/field/StartWorkSession.qml` (двухколоночный, как в референсе):
  поля слева, история заданий + форма нового задания справа (WorkType
  autocomplete, Notes, TaskName авто), [Resume Job]/[Delete Job]/[Open Field
  Only]/[Start New Job]. Кнопка Open в FieldMenu открывает его. Методы
  `fieldOpenOnly/fieldOpenJob/fieldOpenNewJob/fieldDeleteJob/fieldRequestJobList`
  проверены (newJob=3, listSize=2, fieldOnly=-1, resume=3).
- **AgShare JSON** ✅ — массив `jobs` с per-job данными; legacy JSON без заданий
  → default-задание. **Round-trip проверен: 1 задание, 2934 патча — совпадение.**

Проверка полным циклом (симулятор): создание поля + задания → движение с
включёнными секциями → покрытие накапливается (workedArea 19.6 м²) → при
закрытии частичный патч сбрасывается в задание (patchesInJob=1), статус
`done`, площадь записана в задание. Удаление поля, per-job сохранение и
guard «только поле» также проверены end-to-end.

Осталось (по желанию): визуальная проверка переключения заданий с
перерисовкой покрытия на дисплее платы.

## Цель

Сейчас у поля одно покрытие (patches) на всё поле. Добавить **список заданий
(Job)** на поле: постоянная геометрия общая для всех заданий, а покрытие и
сессионные данные — свои у каждого задания. Оператор, обрабатывающий одно поле
дважды за сезон, видит проход 1 и проход 2 раздельно.

## Принятые решения

1. **Per-job сущности:** `patches`, `yield_records`, `contours`, `recpaths`.
   **Общие (field-level):** `boundaries`, `headlands`, `tracks`, `flags`,
   `tram`, `tram_lines`, `headlines`, `elevation`.
2. **UI «открыть поле» — как в референсе:** двухколоночный `StartWorkSession`
   (поля слева, задания выбранного поля + форма нового задания справа).
3. **Метаданные задания (полные, без uturn):** `task_name`, `work_type`,
   `notes`, `started_at`, `ended_at`, `last_opened_at`, `status`,
   `area_worked`, `distance_m`.
4. **Статусы:** только `in_progress` / `done` (без `abandoned`).
5. **Счётчик разворотов НЕ добавляем** (`uturn_count` убран). Статистика
   задания: площадь (из патчей) + дистанция.
6. **Покрытие на карте:** только активного задания; переключение задания —
   перерисовка.
7. **«Открыть только поле»:** геометрия без активной сессии; запись покрытия/
   урожая/контура/пути заблокирована (read-only), пока не создано/не возобновлено
   задание.

## Модель данных (gpkg)

### Новая таблица `jobs`
```sql
CREATE TABLE IF NOT EXISTS jobs (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  task_name TEXT NOT NULL,
  work_type TEXT DEFAULT '',
  notes TEXT DEFAULT '',
  started_at TEXT, ended_at TEXT, last_opened_at TEXT,
  status TEXT NOT NULL DEFAULT 'in_progress',   -- in_progress | done
  area_worked REAL DEFAULT 0,
  distance_m REAL DEFAULT 0,
  UNIQUE(field_id, task_name));
CREATE INDEX IF NOT EXISTS idx_jobs_field ON jobs(field_id);
```
Регистрация в `gpkg_contents` как `attributes` (без геометрии) → в QGIS
видна как таблица.

### Перепривязка сущностей
В `patches`, `contours`, `recpaths`, `yield_records` добавить
`job_id INTEGER REFERENCES jobs(id) ON DELETE CASCADE` (колонку `field_id`
оставить для cascade и фильтра в QGIS). Индекс по `job_id`.

Миграция существующих БД: `ALTER TABLE … ADD COLUMN job_id` (проверка через
`PRAGMA table_info`, т.к. `IF NOT EXISTS` для колонок SQLite не поддерживает).

### Миграция данных (ensureDefaultJob)
Если у поля есть покрытие/сессионные строки, но нет заданий — создать
задание `imported-<дата>` (`work_type='Unknown'`,
`notes='Imported from legacy field'`, `status='done'`) и присвоить ему
существующие `patches/contours/recpaths/yield_records` (где `job_id IS NULL`).
Идемпотентно. Запускается при открытии поля и в фоновой миграции.

## FieldStore API

### Job CRUD
- `int createJob(int fieldId, const JobRec &rec)` → id;
- `QList<JobSummary> jobsForField(int fieldId)` (свежие сверху по last_opened_at);
- `bool jobById(int id, JobRec &out)`;
- `bool updateJob(const JobRec &rec)` (статус/timestamps/статистика);
- `bool deleteJob(int id)`;
- `int lastJob(int fieldId)` (последнее открытое задание, -1 если нет);
- `int ensureDefaultJob(int fieldId)` (миграция, возвращает id задания).

`JobRec`: id, fieldId, taskName, workType, notes, startedAt, endedAt,
lastOpenedAt, status, areaWorked, distanceM.
`JobSummary`: id, fieldId, taskName, workType, lastOpenedAt, status, areaWorked.

### Re-key по jobId
Методы принимают `jobId` вместо `fieldId`:
`appendPatches/loadPatches`, `appendContours/loadContours`,
`saveRecPaths/loadRecPaths`, `appendYieldRecords/loadYieldRecords`,
`clearCoverage`. Внутри — `WHERE job_id=?`; `field_id` заполняется из задания.
`patch_index/strip_index/row_index` считаются в рамках задания.

## Интеграция в FormGPS

- Новый член `int m_storeJobId = -1` (-1 = поле без активного задания).
- `fileOpenFieldFromStore(fieldId, flags, jobId)`: общая геометрия грузится
  всегда; per-job сущности — только при `jobId>0`. При `jobId=-1` покрытие/
  урожай/контур/путь не грузятся, запись сессии заблокирована.
- `storeSaveSections/storeSaveContour/storeSaveRecPath` +
  `Yield::saveYieldDataToStore` + автосейв (`formgps_position.cpp`) → ключ
  `m_storeJobId`; guard при `m_storeJobId<=0`.
- **Жизненный цикл:**
  - `startNewJob(fieldId, workType, notes, taskName)` → createJob,
    `m_storeJobId=id`, сброс сессионной статистики, status=in_progress;
  - `resumeJob(jobId)` → status=in_progress, ended_at=null, last_opened_at=now,
    `m_storeJobId=id`, загрузка покрытия задания;
  - `closeJob()` → площадь из патчей + дистанция → updateJob(status=done,
    ended_at=now), `m_storeJobId=-1`.
- **Статистика:** площадь уже считается из патчей при загрузке; `distanceUser`
  копится в `formgps_position.cpp` → сохранять в задание при закрытии.
- `deleteAppliedArea` → `clearCoverage(m_storeJobId)`.
- Настройка `f_currentJob` (id последнего задания) рядом с `f_currentDir`.
- `FileSaveEverythingBeforeClosingField` → при активном задании закрыть его
  (статистика + status=done) перед закрытием поля.

## UI (как в референсе)

Новый `qml/field/StartWorkSession.qml` (заменяет `FieldOpen.qml` в потоке
открытия), двухколоночный:
- **Левая колонка — поля:** список `Name | Dist км | га`, сортировка,
  `[+ Новое поле]`.
- **Правая колонка — выбранное поле:** заголовок (имя, площадь границы,
  last opened); **история заданий** `TaskName | WorkType | LastOpen | Status`
  (тап → resume, `[Удалить задание]`); **форма нового задания**: WorkType
  (autocomplete: seed fertilizing/spraying/seeding/cultivating/tillage/
  harvesting + прошлые значения), Notes (`[Use Last]`), TaskName
  (авто `ГГГГ-ММ-ДД_тип`); кнопки `[Открыть только поле]` `[Начать задание]`.
- Активное задание нельзя удалить.

`FieldInterface` (новые сигналы/свойства):
- `openFieldOnly(name)`, `openFieldResumingJob(name, jobId)`,
  `openFieldStartingNewJob(name, workType, notes, taskName)`;
- `deleteJob(jobId)`, `jobList` (для выбранного поля), `workTypeSuggestions`.

`FieldMenu.qml`: **Resume** → последнее поле + последнее задание; **Open** →
`StartWorkSession`. Активное задание показывать рядом с именем поля.

## AgShare JSON

`storeFieldFullJson`/`storeImportFieldFromJson`: массив `jobs`, per-job
сущности внутри заданий. Обратная совместимость: JSON без заданий → создать
default-задание и положить туда сессионные данные.

## QGIS

Таблица `jobs`; в `patches/contours/recpaths/yield_records` колонка `job_id`
→ фильтр по заданию (join `jobs` по `job_id=id`, фильтр по `task_name`).

## Тесты (`fieldstore_test`)

- Job CRUD, порядок списка, формат task_name по умолчанию.
- Изоляция: два задания одного поля не делят покрытие.
- Миграция: поле с покрытием → synthetic imported-задание, идемпотентность.
- Re-key load/save по jobId.
- Пересчёт площади задания.

## Порядок работ

1. Схема: `jobs` + `job_id` колонки + миграция.
2. FieldStore: Job CRUD + re-key API + ensureDefaultJob.
3. Юнит-тесты.
4. FormGPS: `m_storeJobId`, жизненный цикл, per-job load/save, статистика.
5. UI: `StartWorkSession.qml` + сигналы FieldInterface + Resume/Open.
6. AgShare JSON с заданиями.
7. Сборка, тесты, ручной прогон (поле → 2 задания → раздельное покрытие →
   resume → закрытие со статистикой).

## Вне масштаба

- Счётчик разворотов, статус `abandoned`.
- Одновременные задания нескольких машин на одном поле.
- Показ покрытия всех заданий слоями (только активное).
- Облачная синхронизация незавершённых заданий.