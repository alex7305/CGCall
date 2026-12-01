

/** \file
 * @brief member function of the UI_Constructor class
 *  process Rx queue activity
 */

#include "JS8_UI/mainwindow.h"
#include "JS8_Main/MessageEncryption.h"

void UI_Constructor::processRxActivity() {
    if (m_rxActivityQueue.isEmpty()) {
        return;
    }

    int freqOffset = freq();

    qCDebug(mainwindow_js8)
        << m_messageBuffer.count() << "message buffers open";

    // one transaction for the whole drain - each logged station persists,
    // and a busy cycle would otherwise pay one autocommit per row
    m_activityStorage->beginBatch();

    while (!m_rxActivityQueue.isEmpty()) {
        ActivityDetail d = m_rxActivityQueue.dequeue();

        if (canSendNetworkMessage()) {
            sendNetworkMessage(
                "RX.ACTIVITY", d.text,
                {{"_ID", QVariant(-1)},
                 {"FREQ", QVariant(d.dial + d.offset)},
                 {"DIAL", QVariant(d.dial)},
                 {"OFFSET", QVariant(d.offset)},
                 {"SNR", QVariant(d.snr)},
                 {"SPEED", QVariant(d.submode)},
                 {"TDRIFT", QVariant(d.tdrift)},
                 {"UTC", QVariant(d.utcTimestamp.toMSecsSinceEpoch())},
                 {"BITS", QVariant(d.bits)}});
        }

        // use the actual frequency and check its delta from our current
        // frequency meaning, if our current offset is 1502 and the d.freq is
        // 1492, the delta is <= 10;
        bool shouldDisplay =
            abs(d.offset - freqOffset) <= JS8::Submode::rxThreshold(d.submode);

        int prevOffset = d.offset;
        if (hasExistingMessageBuffer(d.submode, d.offset, false, &prevOffset) &&
            ((m_messageBuffer[prevOffset].cmd.to == m_config.my_callsign()) ||
             // (isAllCallIncluded(m_messageBuffer[prevOffset].cmd.to))     ||
             // // uncomment this if we want to incrementally print allcalls
             (isGroupCallIncluded(m_messageBuffer[prevOffset].cmd.to)))) {
            d.isBuffered = true;
            shouldDisplay = true;

            if (!m_messageBuffer[prevOffset].compound.isEmpty()) {
                // qCDebug(mainwindow_js8) << "should display compound too
                // because at this point it hasn't been displayed" <<
                // m_messageBuffer[prevOffset].compound.last().call;

                auto lastCompound = m_messageBuffer[prevOffset].compound.last();

                // fixup compound call incremental text
                d.text = QString("%1: %2").arg(lastCompound.call).arg(d.text);
                d.utcTimestamp =
                    qMin(d.utcTimestamp, lastCompound.utcTimestamp);
            }

        } else if (d.isDirected && d.text.contains("<....>")) {
            // if this is a _partial_ directed message, skip until the complete
            // call comes through.
            continue;

        } else if (d.isDirected &&
                   (d.text.contains(": HB ") ||
                    d.text.contains(": @ALLCALL HB"))) {
            // if this is a heartbeat, process elsewhere...
            continue;
        }

        // if this is the first data frame of a standard message, parse the
        // first word callsigns and spot them :)
        if ((d.bits & Varicode::JS8CallFirst) == Varicode::JS8CallFirst &&
            !d.isDirected && !d.isCompound) {
            auto calls = Varicode::parseCallsigns(d.text);
            if (!calls.isEmpty()) {
                auto theirCall = calls.first();
                if (d.text.startsWith(theirCall) &&
                    d.text.mid(theirCall.length(), 1) == ":") {
                    CallDetail cd = {};
                    cd.call = theirCall;
                    cd.dial = d.dial;
                    cd.offset = d.offset;
                    cd.snr = d.snr;
                    cd.bits = d.bits;
                    cd.tdrift = d.tdrift;
                    cd.utcTimestamp = d.utcTimestamp;
                    cd.submode = d.submode;
                    logCallActivity(cd, true);
                }
            }
        }

        // TODO: incremental printing of directed messages
        // Display if:
        // 1) this is a directed message header "to" us and should be
        // buffered... 2) or, this is a buffered message frame for a buffer with
        // us as the recipient.

        if (!shouldDisplay) {
            continue;
        }

        bool isFirst =
            (d.bits & Varicode::JS8CallFirst) == Varicode::JS8CallFirst;
        bool isLast = (d.bits & Varicode::JS8CallLast) == Varicode::JS8CallLast;

        // Mk-II treats every non-directed, non-compound application data
        // message as encrypted. JS8 native directed commands remain native.
        bool encryptedMessage = false;
        if (isFirst && !d.isDirected && !d.isCompound) {
            m_encryptedRxBuffers.insert(d.offset, d.text);
            encryptedMessage = true;
        } else if (!isFirst && m_encryptedRxBuffers.contains(d.offset)) {
            m_encryptedRxBuffers[d.offset].append(d.text);
            encryptedMessage = true;
        }

        if (encryptedMessage) {
            if (!isLast) {
                continue;
            }

            QString const completeMessage = m_encryptedRxBuffers.take(d.offset);
            int const separator = completeMessage.indexOf(QLatin1Char(':'));
            QString const senderCall = separator >= 0
                ? completeMessage.left(separator).trimmed() : QString{};
            QString const prefix = separator >= 0
                ? completeMessage.left(separator + 1) + QLatin1Char(' ')
                : QString{};
            QString const ciphertext = separator >= 0
                ? completeMessage.mid(separator + 1).trimmed()
                : completeMessage.trimmed();
            QString plaintext;

            if (!m_config.message_encryption_enabled() ||
                !MessageEncryption::decrypt(
                    ciphertext, m_config.message_encryption_key(), &plaintext)) {
                d.text = prefix + tr("[DECRYPTION FAILED]");
            } else {
                d.text = prefix + plaintext;

                // Encrypted OPS/ACK application templates arrive as ordinary
                // JS8 data messages. Restore their existing inbox behavior
                // only after the complete message has been decrypted.
                CommandDetail command = {};
                bool deliver = false;
                QString const myId =
                    Varicode::stationIdFromCallsign(m_config.my_callsign());

                if (Varicode::isOpsText(plaintext)) {
                    QString const packed = Varicode::packOpsText(plaintext, senderCall);
                    quint32 fromValue = 0;
                    quint32 toValue = 0;
                    bool underway = false;
                    int latMin = 0;
                    int lonMin = 0;
                    int course = -1;
                    int speed = 0;
                    if (!packed.isEmpty() && Varicode::unpackOpsFrame(
                            packed, &fromValue, &toValue, &underway,
                            &latMin, &lonMin, &course, &speed)) {
                        command.from = Varicode::formatStationId(false, fromValue);
                        command.to = toValue == 0
                            ? QStringLiteral("ALL")
                            : Varicode::formatStationId(true, toValue);
                        command.cmd = QStringLiteral("OPS");
                        deliver = toValue == 0 || command.to == myId ||
                                  m_config.my_groups().contains(command.to);
                    }
                } else if (Varicode::isAckText(plaintext)) {
                    QString const packed = Varicode::packAckText(plaintext, senderCall);
                    bool over = false;
                    if (!packed.isEmpty() && Varicode::unpackAckFrame(
                            packed, &command.to, &command.from, &over)) {
                        command.cmd = QStringLiteral("ACK");
                        deliver = command.to == myId;
                    }
                }

                if (deliver) {
                    command.isCompound = false;
                    command.isBuffered = false;
                    command.dial = d.dial;
                    command.offset = d.offset;
                    command.utcTimestamp = d.utcTimestamp;
                    command.snr = d.snr;
                    command.bits = d.bits;
                    command.text = plaintext;
                    command.tdrift = d.tdrift;
                    command.submode = d.submode;
                    command.relayPath = command.from;

                    CallDetail call = {};
                    call.call = command.from;
                    call.bits = command.bits;
                    call.snr = command.snr;
                    call.dial = command.dial;
                    call.offset = command.offset;
                    call.utcTimestamp = command.utcTimestamp;
                    call.tdrift = command.tdrift;
                    call.submode = command.submode;
                    logCallActivity(call, false);
                    addCommandToMyInbox(command);
                }
            }
        }

        // if we're the last message, let's display our EOT character
        if (isLast) {
            d.text = QString("%1 %2 ")
                         .arg(Varicode::rstrip(d.text))
                         .arg(m_config.eot());
        }

        // log it to the display!
        displayTextForFreq(d.text, d.offset, d.utcTimestamp, false, isFirst,
                           isLast);

        // If we've received a message to be displayed, we should no longer call
        // CQ.
        if (m_cq_loop->isActive()) {
            qCDebug(mainwindow_js8)
                << "Canceling calling CQ loop to priorize incoming messages.";
            m_cq_loop->onLoopCancel();
        }

        if (isLast) {
            clearOffsetDirected(d.offset);
        }

        if (isLast && !d.isBuffered) {
            // buffered commands need the rxFrameBlockNumbers cache so it can
            // fixup its display all other "last" data frames can clear the
            // rxFrameBlockNumbers cache so the next message will be on a new
            // line.
            m_rxFrameBlockNumbers.remove(d.offset);
        }
    }

    m_activityStorage->endBatch();
}
