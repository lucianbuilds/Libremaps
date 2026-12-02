// Included only by the dedicated XIAO gateway's SerialModule.cpp.
void SerialModule::sendOfflineMapsGps(){
    const uint32_t now=millis();
    if(!isSendingPackets()||!checkIsConnected()){
        OfflineMapsGateway::disconnected();return;
    }
    if(!OfflineMapsGateway::due(now))return;
    // This writes ONLY this SerialModule's StreamAPI. It does not enqueue a
    // packet to the shared phone queue, Bluetooth, MQTT, router or LoRa radio.
    memset(&fromRadioScratch,0,sizeof(fromRadioScratch));
    fromRadioScratch.which_payload_variant=meshtastic_FromRadio_packet_tag;
    auto &packet=fromRadioScratch.packet;
    packet.from=packet.to=nodeDB->getNodeNum();
    packet.which_payload_variant=meshtastic_MeshPacket_decoded_tag;
    packet.decoded.portnum=meshtastic_PortNum_PRIVATE_APP;
    packet.decoded.payload.size=OfflineMapsGpsWire::Size;
    if(!OfflineMapsGateway::payload(packet.decoded.payload.bytes,sizeof(packet.decoded.payload.bytes),now))return;
    // rx_time/rx_rssi/rx_snr/via_mqtt are zero: this is not an RF reception.
    const size_t length=pb_encode_to_bytes(txBuf+4,MAX_TO_FROM_RADIO_SIZE,&meshtastic_FromRadio_msg,&fromRadioScratch);
    if(length){emitTxBuffer(length);OfflineMapsGateway::emitted(now);}
}
