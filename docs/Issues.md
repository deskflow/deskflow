## Important
 If your having an issue. Always try the [continuous](https://github.com/deskflow/deskflow/releases/tag/continuous) version. <br/>
 Many bugs are fixed between releases and yours could be one of them.

## Note
 When providing version information always use the copy button on the about dialog.<br/>
 This will include the version as well as the OS Type OS Version, Processor Architecture, and session type
 
### If You have Found an issue not fixed by continuous

Check the existing [issues](https://github.com/deskflow/deskflow/issues?q=is%3Aissue) to see if someone has reported the issue your experiencing. When searching include closed issues as they may regression, the issue be resolved or be misunderstanding.

If a matching or similar issues exists there is no need to comment unless your comment add new information to help solve the bug. An example of a useful comment could be your platform not matching the reporters if an issues is said to be on a specific platform only. We would like to keep the issues comments on topic and uncluttered as some issues can take some time and much discussion to resolve. In most cases you should only :+1: to the issues description.

### Windows client stops responding when a different window is active

On the client PC, first try moving and clicking in an ordinary window. If input stops only when an administrator application has focus, exit Deskflow from its notification-area menu and launch your trusted client copy using **Run as administrator**. For the Windows portable ZIP you can also open `Start-Deskflow-with-UAC.cmd`. Approve the Windows prompt locally and reconnect. This applies to applications on the regular desktop. Respond to secure-desktop prompts with the client's local input when using the portable edition. An installed copy offers separate background service settings.

If an ordinary application still reproduces the problem, capture both Deskflow logs around one screen crossing. Include whether the server reports switching to the client, whether the client reports entering, whether Windows rejected simulated input, and the arrangement of the client's monitors.

### Creating new issues

 When in doubt start by [asking a question](https://github.com/deskflow/deskflow/discussions/new?category=q-a)

  1. Enable debug level in your log to capture the log the next time the issue happens.
  1. Create A [New Issue](https://github.com/deskflow/deskflow/issues/new/choose)
  1. When reporting issues make sure you include the initial version tested as well as the version of the continuous used when testing. Use the about dialogs copy button to get this information.
  1. Include logs when reporting 
  1. Use `<details> <summary><h3>TITLE</h3></summary LONG BLOCK TEXT</details>` tags to wrap logs and other lengthy blocks so they are collapse-able
  1. Fill out the bug form completely, when relevant include info about the both server and clients
