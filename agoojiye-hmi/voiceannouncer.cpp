#include "voiceannouncer.h"

#include <QProcess>
#include <QStandardPaths>

#ifdef AGOOJIYE_HAS_TTS
#include <QLocale>
#endif

namespace {
// Langue de l'annonce. L'interface est en français ; c'est aussi ce que Qt
// cherche parmi les voix du système.
constexpr auto kLanguage = "fr";
// Débit, dans l'échelle de spd-say (-100 à 100). Équivaut au -0.15 réglé sur
// Qt TextToSpeech : un peu posé, ton d'accueil.
constexpr auto kRate = "-15";

// Vide la file du démon de synthèse (`spd-say -C`).
//
// Jamais avec la sortie de l'application : un `spd-say` lancé en détaché
// hérite sinon de ses descripteurs, et s'il reste bloqué (démon qui ne répond
// pas), il garde ouverte la sortie que lit le programme qui nous a lancés —
// qui attend alors indéfiniment. Et jamais sans limite de temps : `wait` borne
// l'attente, l'interface ne doit pas geler pour une voix.
void cancelSpeech(const QString &spdSay, bool wait)
{
    QProcess p;
    p.setProgram(spdSay);
    p.setArguments({ QStringLiteral("-C") });
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!wait) {
        p.startDetached();
        return;
    }
    p.start();
    if (!p.waitForFinished(500)) {
        p.kill();
        p.waitForFinished(200);
    }
}
}

VoiceAnnouncer::VoiceAnnouncer(QObject *parent)
    : QObject(parent)
{
#ifdef AGOOJIYE_HAS_TTS
    m_tts = new QTextToSpeech(this);

    // Voix française si le système en propose une ; sinon on garde la voix par
    // défaut plutôt que de renoncer à parler.
    for (const QLocale &loc : m_tts->availableLocales()) {
        if (loc.language() == QLocale::French) {
            m_tts->setLocale(loc);
            break;
        }
    }

    m_tts->setRate(-0.15);
    m_tts->setPitch(0.0);
    m_tts->setVolume(0.9);

    connect(m_tts, &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State s) {
        setSpeaking(s == QTextToSpeech::Speaking);
    });
#endif

    // Repli, monté seulement si Qt n'a pas trouvé de moteur : c'est le cas
    // courant, le plugin Qt manquant bien plus souvent que speech-dispatcher.
    if (!ttsReady()) {
        m_spdSay = QStandardPaths::findExecutable(QStringLiteral("spd-say"));
        if (!m_spdSay.isEmpty()) {
            m_spd = new QProcess(this);
            // `spd-say -w` rend la main quand la phrase est finie, ce qui donne
            // l'état « parle » sans bloquer l'interface : c'est le processus
            // qui attend, pas nous.
            connect(m_spd, &QProcess::started, this, [this] { setSpeaking(true); });
            connect(m_spd, &QProcess::finished, this, [this] {
                // La suivante enchaîne sans repasser par « muet » : l'écoute
                // ne se rouvre pas entre deux phrases de la même réponse.
                if (!m_queue.isEmpty())
                    speakNext();
                else
                    setSpeaking(false);
            });
        }
    }
}

VoiceAnnouncer::~VoiceAnnouncer()
{
    // Fermer l'application pendant une annonce ne doit pas laisser un `spd-say`
    // derrière — ni la phrase se poursuivre une fois l'écran éteint.
    // La file d'abord : tuer le processus déclenche « fini », qui sinon
    // lancerait la phrase suivante pendant la destruction.
    m_queue.clear();
    if (m_spd && m_spd->state() != QProcess::NotRunning) {
        m_spd->kill();
        m_spd->waitForFinished(300);
        cancelSpeech(m_spdSay, false);
    }
}

bool VoiceAnnouncer::ttsReady() const
{
#ifdef AGOOJIYE_HAS_TTS
    return m_tts && m_tts->state() != QTextToSpeech::Error;
#else
    return false;
#endif
}

bool VoiceAnnouncer::available() const
{
    return ttsReady() || !m_spdSay.isEmpty();
}

void VoiceAnnouncer::speak(const QString &text)
{
#ifdef AGOOJIYE_HAS_TTS
    if (ttsReady()) {
        m_tts->say(text);
        return;
    }
#endif
    if (!m_spd)
        return;
    m_queue.append(text);
    if (m_spd->state() == QProcess::NotRunning)
        speakNext();
}

void VoiceAnnouncer::speakNext()
{
    if (m_queue.isEmpty())
        return;
    // « -- » : la phrase n'est jamais lue comme une option, même si elle
    // commence par un tiret (« -C » viderait la file, « -o » changerait de
    // moteur). Le texte peut venir du modèle de langage : il ne décide pas des
    // options.
    m_spd->start(m_spdSay, { "-w", "-l", kLanguage, "-r", kRate, "--", m_queue.takeFirst() });
}

void VoiceAnnouncer::stop()
{
#ifdef AGOOJIYE_HAS_TTS
    if (m_tts)
        m_tts->stop();
#endif
    m_queue.clear();
    if (m_spd && m_spd->state() != QProcess::NotRunning) {
        m_spd->kill();
        // Tuer le client ne vide pas la file du démon : il faut l'annuler.
        cancelSpeech(m_spdSay, false);
    }
}

void VoiceAnnouncer::interrupt(const QString &text)
{
#ifdef AGOOJIYE_HAS_TTS
    if (ttsReady()) {
        m_tts->stop();
        m_tts->say(text);
        return;
    }
#endif
    if (!m_spd)
        return;
    m_queue.clear();
    m_queue.append(text);
    if (m_spd->state() == QProcess::NotRunning) {
        speakNext();
        return;
    }
    // L'annulation du démon se fait *avant* que l'alerte parte, et on attend
    // qu'elle soit faite : lancée en parallèle, elle pourrait couper l'alerte
    // elle-même. La phrase suivante — l'alerte — part quand le client tué
    // rend la main (voir `finished`).
    cancelSpeech(m_spdSay, true);
    m_spd->kill();
}

void VoiceAnnouncer::setSpeaking(bool s)
{
    if (m_speaking == s)
        return;
    m_speaking = s;
    emit speakingChanged();
}
