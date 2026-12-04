#pragma once

#include <juce_core/juce_core.h>

namespace sound
{
inline juce::String ru(const char* text) { return juce::String::fromUTF8(text); }

inline void installRussianTranslations()
{
    juce::LocalisedStrings::setCurrentMappings(new juce::LocalisedStrings(ru(R"translations(
language: Russian
countries: ru
"Audio device type:" = "Аудиодрайвер"
"Input:" = "Вход"
"Output:" = "Выход"
"Device:" = "Устройство"
"none" = "Отключено"
"Active input channels:" = "Входные каналы"
"Active output channels:" = "Выходные каналы"
"(no audio input channels found)" = "Входные каналы недоступны"
"(no audio output channels found)" = "Выходные каналы недоступны"
"Sample rate:" = "Частота дискретизации"
"Audio buffer size:" = "Размер буфера"
"Control Panel" = "Панель драйвера"
"Opens the device's own control panel" = "Открывает панель управления аудиодрайвера"
"Reset Device" = "Перезапустить устройство"
"Resets the audio interface - sometimes needed after changing a device's properties in its custom control panel" = "Перезапускает аудиоинтерфейс после изменения настроек в панели драйвера"
"Test" = "Тест"
"Plays a test tone" = "Воспроизводит тестовый сигнал на выбранном выходе"
"Error when trying to open audio device!" = "Ошибка открытия аудиоустройства"
"(no choices)" = "Нет вариантов"
"file:" = "Файл"
"Choose" = "Выбрать"
"Save" = "Сохранить"
"Open" = "Открыть"
"Cancel" = "Отмена"
"Close" = "Закрыть"
"OK" = "ОК"
"Go up to parent directory" = "В папку выше"
"Hard Drive" = "Диск"
"CD/DVD drive" = "Привод CD/DVD"
"Home folder" = "Домашняя папка"
"Documents" = "Документы"
"Music" = "Музыка"
"Pictures" = "Изображения"
"Desktop" = "Рабочий стол"
"File already exists" = "Файл уже существует"
"There's already a file called: FLNM" = "Файл с именем FLNM уже существует"
"Are you sure you want to overwrite it?" = "Заменить файл?"
"Overwrite" = "Заменить"
"New Folder" = "Новая папка"
"Please enter the name for the folder" = "Введите название папки"
"Create Folder" = "Создать папку"
"Couldn't create the folder!" = "Не удалось создать папку"
"Cut" = "Вырезать"
"Copy" = "Копировать"
"Paste" = "Вставить"
"Delete" = "Удалить"
"Select All" = "Выделить всё"
"Undo" = "Отменить"
"Redo" = "Повторить"
)translations"), false));
}
}
