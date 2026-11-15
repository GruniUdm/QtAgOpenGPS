#ifndef BACKENDACCESS_H
#define BACKENDACCESS_H

#define CONCAT(a, b) a ## b

// The pointer assignment must stay outside Q_ASSERT: Q_ASSERT expands to
// nothing when QT_NO_DEBUG is defined, which would leave _ptr uninitialized.
#define BACKEND_TRACK(NAME) CTrack *CONCAT(NAME, _ptr) = qobject_cast<CTrack *>(Backend::instance()->m_track); \
    Q_ASSERT(CONCAT(NAME, _ptr) && "Backend::m_track is not a CTrack"); \
    CTrack &NAME = *CONCAT(NAME, _ptr);

#define BACKEND_YT(NAME) CYouTurn *CONCAT(NAME, _ptr) = qobject_cast<CYouTurn *>(Backend::instance()->m_yt); \
    Q_ASSERT(CONCAT(NAME, _ptr) && "Backend::m_yt is not a CYouTurn"); \
    CYouTurn &NAME = *CONCAT(NAME, _ptr);

#endif // BACKENDACCESS_H
