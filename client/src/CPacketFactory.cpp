#include "CPacketBuffer.h"
#include "CServerTime.h"
#include "network/packet.h"
#include "stdafx.h"

// the stream always reads groups of 4 bytes, so the last one could be out of the packet
static const uint8_t* PadPacket(const uint8_t* data, int dataSize)
{
    static std::vector<uint8_t> buffer;
    buffer.assign(data, data + dataSize);
    buffer.resize(buffer.size() + sizeof(uint32_t));
    return buffer.data();
}

static constexpr server_time_t MAX_CLOCK_CORRECTION_MS = 1000;

void CPacketFactory::Send(Packet& packet)
{
    static uint8_t packetBuffer[10 * 1024];
    memset(packetBuffer, 0, sizeof(packetBuffer));  // is this necessary?

    serialize::WriteStream writeStream = serialize::WriteStream(packetBuffer, sizeof(packetBuffer));

    uint16_t packetType = static_cast<uint16_t>(packet.GetType());
    writeStream.SerializeBits(packetType, 16);

    if (packet.GetChannel() != ePacketChannel::SYSTEM)  // <=v0.2.2-alpha compatibility
    {
        // The clock is corrected twice a second and can go back a few milliseconds. The others process the packets by this time,
        // so the deletion of a car could be processed before its creation, and the car stayed there forever
        static server_time_t lastSentTime = 0;
        if (CServerTime::IsSynced() && static_cast<int32_t>(lastSentTime - g_serverTime) > 0 &&
            lastSentTime - g_serverTime < MAX_CLOCK_CORRECTION_MS)
        {
            packet.serverTime = lastSentTime;
        }
        else
        {
            packet.serverTime = lastSentTime = g_serverTime;
        }
        writeStream.SerializeBits(packet.serverTime, 32);
    }

    if (!packet.SerializeWrite(writeStream))
    {
        logger::warn("SerializeWrite (packet type #%d) returned false", packetType);
        return;
    }
    writeStream.Flush();

    SPacketRecord packetRecord{};
    packetRecord.m_nSize = writeStream.GetBytesProcessed();
    packetRecord.m_serverTime = g_serverTime;
    packetRecord.m_bInbound = false;
    packetRecord.m_bOutbound = true;
    packetRecord.m_packetType = static_cast<ePacketType>(packetType);
    packetRecord.m_sContent = packet.ToString();
    GetPacketFactory().AddPacketRecord(packetRecord, g_serverTime);

    ePacketChannel packetChannel = packet.GetChannel();
    ePacketReliability packetReliability = GetChannelReliability(packetChannel);

    CNetwork::SendPacket(writeStream.GetData(), writeStream.GetBytesProcessed(), packetChannel, packetReliability);
}

void CPacketFactory::Receive(const uint8_t* data, int dataSize)
{
    serialize::ReadStream readStream = serialize::ReadStream(PadPacket(data, dataSize), dataSize);

    uint32_t tempPacketType = 0;
    if (!readStream.SerializeBits(tempPacketType, 16))
    {
        logger::warn("SerializeBits couldn't read tempPacketType");
        return;
    }
    ePacketType packetType = static_cast<ePacketType>(tempPacketType);

    Packet* pProtPacket = m_map[packetType];
    if (pProtPacket == nullptr)
    {
        logger::warn("Couldn't find packet instance of #%d", packetType);
        return;
    }

    server_time_t serverTime = 0;
    if (pProtPacket->GetChannel() != ePacketChannel::SYSTEM)  // <=v0.2.2-alpha compatibility
    {
        if (!readStream.SerializeBits(serverTime, 32))
        {
            logger::warn("SerializeBits couldn't read serverTime");
            return;
        }
    }

    if (!pProtPacket->SerializeRead(readStream))
    {
        logger::warn("SerializeRead (packet type #%d) returned false", packetType);
        return;
    }

    Packet* pPacket = pProtPacket->Clone();  // will be deleted in the packet buffer later
                                             // TODO: find a better solution to allocate packets and dont use the heap
    pPacket->serverTime = serverTime;
    GetPacketBuffer().Receive(pPacket);
}

void CPacketFactory::RegisterPacket(Packet* pPacket)
{
    assert(pPacket != nullptr);

    m_map[pPacket->GetType()] = pPacket;
}
