# Security

Please report vulnerabilities privately with **Report a vulnerability** on the repository's Security
tab, not in a public issue. Include the version or commit and the steps to reproduce the problem.
Remove real host names, topics and credentials from logs and screenshots.

Things to know when using the application:

- Without encryption, MQTT sends the username, password and messages as plain text.
- Turning off **Check that the broker's certificate is trusted** lets anyone on the network path impersonate the broker.
- On macOS, a password is stored in Keychain when you press **Save**. Other connection settings,
  including the username and certificate file paths, are stored in the ordinary application settings
  after a successful connection.
