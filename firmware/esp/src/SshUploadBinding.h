#pragma once
// Protocol types are included globally by ShellBuild, not inside the sketch's
// anonymous owner namespace (which would shadow the shared BoardS3 namespace).
ManagedTransferFiles sshTransferFiles(transferFileRequest);
uint32_t sshTransferToken=0,sshTransferRevision=0;
#if BOARD_SCP_ENABLED
BoardS3::ScpUpload sshUpload;
#endif
#if BOARD_SFTP_ENABLED
std::unique_ptr<BoardS3::SftpSession<ManagedTransferFiles>> sshSftp;
#endif
void resetSshTransfer(){
  sshTransferFiles.cancel();sshTransferToken=sshTransferRevision=0;
#if BOARD_SCP_ENABLED
  sshUpload=BoardS3::ScpUpload{};
#endif
#if BOARD_SFTP_ENABLED
  sshSftp.reset();
#endif
}
bool startSshTransfer(const BoardS3::SshTransport::Packet& packet){
#if BOARD_SFTP_ENABLED
  if(packet.kind==BoardS3::SshTransport::Sftp){
    sshSftp.reset(new(std::nothrow) BoardS3::SftpSession<ManagedTransferFiles>(sshTransferFiles));return sshSftp&&sshSftp->ready();
  }
#endif
#if BOARD_SCP_ENABLED
  if(packet.kind==BoardS3::SshTransport::FileWrite&&packet.size&&packet.size<=64){char name[65]{};memcpy(name,packet.bytes,packet.size);sshUpload.start(name);return true;}
#endif
  return false;
}
bool inputSshTransfer(uint8_t byte){
#if BOARD_SFTP_ENABLED
  if(sshSftp)return sshSftp->input(byte);
#endif
#if BOARD_SCP_ENABLED
  return sshUpload.input(byte,sshTransferFiles);
#else
  return false;
#endif
}
void serviceSshTransfer(){
  if(!sshTransferToken)return;
  auto emit=[](const uint8_t* bytes,size_t count){return deviceSsh.output(sshTransferToken,sshTransferRevision,bytes,count);};
#if BOARD_SFTP_ENABLED
  if(sshSftp){sshSftp->service(emit);if(sshSftp->failed())deviceSsh.close(sshTransferToken);return;}
#endif
#if BOARD_SCP_ENABLED
  sshUpload.service(sshTransferFiles,emit);
  if(sshUpload.phase()==BoardS3::ScpUpload::Done||sshUpload.reported())deviceSsh.finish(sshTransferToken,sshUpload.reported()?1:0);
#endif
}
