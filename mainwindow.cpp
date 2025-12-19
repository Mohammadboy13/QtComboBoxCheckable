#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QStandardItemModel>
#include <QComboBox>
#include <QListView>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    standardItems = new QStandardItemModel(4, 1, this);  // parent to avoid leak

    QStringList names;
    names << "All" << "item 1" << "item 2" << "item 3";

    for (int i = 0; i < 4; ++i) {

        QStandardItem *item = new QStandardItem(names[i]);
        item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        item->setData(Qt::Unchecked, Qt::CheckStateRole);

        standardItems->setItem(i, 0, item);
    }

    ui->comboBox->setModel(standardItems);

    // Important: prevent popup from closing when clicking checkboxes
    ui->comboBox->setView(new QListView(ui->comboBox));  // optional, ensures QListView

    // // standardItems = new QStandardItem(4,1);
    // this->standardItems = new QStandardItemModel(4,1);

    // for (int i = 0; i < 4; ++i) {
    //     QStandardItem *item;
    //     if (i==0) {
    //         item = new QStandardItem("All");
    //     }else{
    //         item = new QStandardItem("item %1"+ QString::number(i));
    //     }
    //     item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
    //     item->setData(Qt::Unchecked, Qt::CheckStateRole);

    //     this->standardItems->setItem(i,0,item);
    // }
    // ui->comboBox->setModel(standardItems);


    // ui->comboBox->setEditable(true);
    // for (int i = 1; i <= 10; ++i) {
    //     ui->comboBox->addItem(QString("Item: %1").arg(i));

    // }
    // connect(ui->comboBox,&QSta,this , [this](int var){
    //     if (var == 0) {
    //         ui->label->setText("ALL ACtive");
    //         // ui->comboBox.item
    //     }else{
    //         ui->label->setText("ALL Deactive");
    //     }
    // });

    connect(standardItems, &QStandardItemModel::itemChanged,
            this, &MainWindow::onItemChanged);
}

void MainWindow::onItemChanged(QStandardItem *changedItem)
{
    int row = changedItem->row();

    if (row == 0) {  // "All" was clicked
        Qt::CheckState state = changedItem->checkState();
        // Block signals temporarily to avoid recursion
        standardItems->blockSignals(true);
        for (int i = 1; i < standardItems->rowCount(); ++i) {
            standardItems->item(i, 0)->setCheckState(state);
        }
        standardItems->blockSignals(false);
    } else {  // One of the others was clicked
        QStandardItem *allItem = standardItems->item(0, 0);
        bool allChecked = true;
        for (int i = 1; i < standardItems->rowCount(); ++i) {
            if (standardItems->item(i, 0)->checkState() == Qt::Unchecked) {
                allChecked = false;
                break;
            }
        }
        // Update "All" state without triggering recursion
        standardItems->blockSignals(true);
        allItem->setCheckState(allChecked ? Qt::Checked : Qt::Unchecked);
        standardItems->blockSignals(false);
    }

    // Your label logic (adjust as needed)
    QStandardItem *allItem = standardItems->item(0, 0);
    if (allItem->checkState() == Qt::Checked) {
        ui->label->setText("ALL Active");
    } else {
        ui->label->setText("ALL Deactive");  // or "Some selected" if you prefer
    }
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::on_pushButton_clicked()
{
    ui->label->setText(ui->comboBox->currentText());
}

