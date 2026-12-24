# Tokens and passwords
1. Tools > Additional > Agent Host > Project AI Settings > Secrets > Add: a name such as WEATHER_TOKEN, and the value. It is kept in the password store of the desktop.
2. The program finds it as an environment variable when it runs in the lock.
3. With "Run normally", the variable is not set by this. The user sets it in File > Preferences > Additional > Environment Variables.
Never ask the user to paste a secret into the chat, and never write one into a file. Advise a token with few rights.
