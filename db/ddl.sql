-- Users Table
CREATE TABLE Users (
    UserID INTEGER PRIMARY KEY AUTOINCREMENT,
    Email TEXT NOT NULL,
    FirstName TEXT,
    LastName TEXT,
    LastAction TEXT,
    FirstAction TEXT
);

-- Files Table
CREATE TABLE Files (
    FileID INTEGER PRIMARY KEY AUTOINCREMENT,
    UserID INTEGER,
    FileName TEXT NOT NULL,
    FileHash TEXT,
    AnnotationSentDate DATETIME,
    FOREIGN KEY (UserID) REFERENCES Users(UserID)
);

-- Annotations Table
CREATE TABLE Annotations (
    AnnotationID INTEGER PRIMARY KEY AUTOINCREMENT,
    UserID INTEGER,
    FileID INTEGER,
    AnnotationName TEXT,
    AnnotationXML TEXT,
    AnnotationSentDate DATETIME,
    FOREIGN KEY (UserID) REFERENCES Users(UserID),
    FOREIGN KEY (FileID) REFERENCES Files(FileID)
);

-- Files History Table
CREATE TABLE FilesHistory (
    HistoryID INTEGER PRIMARY KEY AUTOINCREMENT,
    UserID INTEGER,
    FileID INTEGER,
    Action TEXT,
    ActionDate DATETIME,
    FOREIGN KEY (UserID) REFERENCES Users(UserID),
    FOREIGN KEY (FileID) REFERENCES Files(FileID)
);

-- Annotations History Table (optional)
CREATE TABLE AnnotationsHistory (
    HistoryID INTEGER PRIMARY KEY AUTOINCREMENT,
    UserID INTEGER,
    AnnotationID INTEGER,
    Action TEXT,
    ActionDate DATETIME,
    FOREIGN KEY (UserID) REFERENCES Users(UserID),
    FOREIGN KEY (AnnotationID) REFERENCES Annotations(AnnotationID)
);
