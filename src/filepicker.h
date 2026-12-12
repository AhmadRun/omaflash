#pragma once

// Adapted from Omacut (https://github.com/omacom/omacut), MIT License,
// Copyright (c) 2026 David Heinemeier Hansson. Only "open an image" is kept.

#include <QObject>
#include <QUrl>

// The abstract picker lets tests inject a fake instead of the portal.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void openImage() = 0;

signals:
    void openSelected(const QUrl &url);
    void failed(const QString &message);
};
